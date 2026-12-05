// SPDX-License-Identifier: LGPL-2.1-or-later
#include "app_controller.h"
#include "platform_capabilities.h"

#include "cpap/backend/null/null_player.h"
#include "cpap/backend/null/null_video_presenter.h"
#include "cpap/core/log.h"
#include "cpap/input/input_router.h"
#include "cpap/input/input_scope.h"
#include "cpap/player/player_service.h"

#include "remote/http_input_server.h"
#include "remote/remote_control.h"

#if defined(CPAP_WITH_NATIVE_PIPELINE)
#include "backend/native/native_player.h"
#include "backend/native/video_texture_item.h"
#if defined(Q_OS_WIN)
#include "backend/native/d3d11_video_item.h"
#include "pipeline/platform/win32/d3d11_context.h"
#endif
#endif

#ifdef CPAP_WITH_MPV
#include "cpap/backend/mpv/mpv_player.h"
#include "cpap/backend/mpv/mpv_preview_thumbnailer.h"
#include "cpap/backend/mpv/mpv_video_item.h"
#include "cpap/backend/mpv/mpv_video_presenter.h"
#ifdef Q_OS_WIN
#include "cpap/backend/mpv/mpv_native_video_item.h"
#include "cpap/backend/mpv/mpv_native_video_presenter.h"
#endif
#endif

#ifdef CPAP_WITH_SDL3
#include "cpap/input/sdl3/sdl3_gamepad_source.h"
#endif

#ifdef Q_OS_ANDROID
#include "android_jni.h"
#include "android_video_surface.h"
#include "android_vulkan.h"
#endif

#include <QDebug>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickImageProvider>
#include <QQuickGraphicsDevice>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRandomGenerator>
#include <QSettings>
#include <QSGRendererInterface>
#include <QTimer>
#include <QtQml>

#include <memory>

#ifndef CPAP_VERSION
#define CPAP_VERSION "0.1.0"
#endif

int main(int argc, char** argv) {
    // 高分屏：允许 125% / 150% / 175% 等分数缩放，窗口与原生视频子窗口按 DPR 换算
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    QGuiApplication app(argc, argv);

    bool remoteInputEnabled = false;
    quint16 remotePort = 7099;
    QString remoteBind = QStringLiteral("127.0.0.1");
    QString remoteToken;
    {
        const QStringList args = QCoreApplication::arguments();
        for (int i = 0; i < args.size(); ++i) {
            const QString& arg = args.at(i);
            if (arg == QLatin1String("--remote-input")) {
                remoteInputEnabled = true;
            } else if (arg.startsWith(QLatin1String("--remote-input="))) {
                remoteInputEnabled = true;
                const quint16 port = arg.mid(15).toUShort();
                if (port > 0) remotePort = port;
            } else if (arg == QLatin1String("--remote-port") && i + 1 < args.size()) {
                const quint16 port = args.at(++i).toUShort();
                if (port > 0) remotePort = port;
            } else if (arg.startsWith(QLatin1String("--remote-bind="))) {
                remoteBind = arg.mid(14);
            } else if (arg == QLatin1String("--remote-token") && i + 1 < args.size()) {
                remoteToken = args.at(++i);
            }
        }
        if (remoteToken.isEmpty())
            remoteToken = qEnvironmentVariable("CPAP_REMOTE_TOKEN");
    }

    app.setApplicationName(QStringLiteral("cpAnyPlayer"));
    app.setApplicationDisplayName(QStringLiteral("cpAnyPlayer"));
    app.setOrganizationName(QStringLiteral("cpap"));
    app.setApplicationVersion(QStringLiteral(CPAP_VERSION));
    app.setWindowIcon(QIcon(QStringLiteral(":/app.png")));

    // 发行版没有控制台，日志默认写文件，便于用户回报“CPU 高/画面异常”一类问题：
    // %LOCALAPPDATA%\cpap\cpAnyPlayer\logs\cpap.log
    {
        const QString base = qEnvironmentVariable("LOCALAPPDATA");
        const QString dir = base.isEmpty()
            ? QDir::tempPath() + QStringLiteral("/cpAnyPlayer/logs")
            : base + QStringLiteral("/cpap/cpAnyPlayer/logs");
        QDir().mkpath(dir);
        const QString logPath = dir + QStringLiteral("/cpap.log");
        const QByteArray utf8 = logPath.toUtf8();
        cpap::logSetFile(utf8.constData());
        qInfo().noquote() << "[cpap] log file:" << logPath;
    }

    // QML 的 console.log/warn 也落到日志文件里（发行版看不到控制台）
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext&, const QString& msg) {
        cpap::LogLevel level = cpap::LogLevel::Debug;
        switch (type) {
        case QtInfoMsg: level = cpap::LogLevel::Info; break;
        case QtWarningMsg: level = cpap::LogLevel::Warning; break;
        case QtCriticalMsg:
        case QtFatalMsg: level = cpap::LogLevel::Error; break;
        default: level = cpap::LogLevel::Debug; break;
        }
        const QByteArray utf8 = msg.toUtf8();
        cpap::logMessage(level, "qt", utf8.constData());
    });

#ifdef Q_OS_ANDROID
    // FFmpeg（MediaCodec/audiotrack）需要 JavaVM
    cpap::registerAndroidJvm();
#endif
    // 后端选择必须在创建窗口之前确定：mpv 只支持 OpenGL，
    // 而 NativePipeline 的 HDR 叠加需要 Qt 用 D3D11（Qt 6.8 的 HDR 交换链只在该后端实现）。
    bool wantNativeBackend = false;
    {
        const QStringList earlyArgs = QCoreApplication::arguments();
        const int idx = earlyArgs.indexOf(QStringLiteral("--backend"));
        wantNativeBackend =
            earlyArgs.contains(QStringLiteral("--native"))
            || (idx >= 0 && idx + 1 < earlyArgs.size()
                && earlyArgs.at(idx + 1).compare(QStringLiteral("native"),
                                                 Qt::CaseInsensitive) == 0);
    }

    if (wantNativeBackend) {
        // 视频由 libplacebo 渲染，Qt 场景图负责合成 UI；
        // HDR 交给 Qt 的 HDR 交换链（D3D11 后端，Qt 6.8 唯一支持的实现）。
        qputenv("QSG_RHI_BACKEND", "d3d11");
        if (!qEnvironmentVariableIsSet("QSG_RHI_HDR") && !qEnvironmentVariableIsSet("CPAP_FORCE_SDR"))
            qputenv("QSG_RHI_HDR", "scrgb");
    } else {
        // mpv render API 只支持 OpenGL：必须在任何窗口创建前设置。
        QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    }
#ifdef Q_OS_ANDROID
    // 原生视频平面：Qt 表面需要 alpha，才能让下方的视频透出来。
    QQuickWindow::setDefaultAlphaBuffer(true);
#endif

    // 统一控件外观，避免三平台样式分叉。
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    // 渲染 API 设置（重启生效）：auto / vulkan / d3d11。
    // 必须在创建 mpv 后端之前写入环境变量；命令行 --vk/--gpu 可覆盖。
    {
        QSettings startupSettings;
        const QString gpuApi = startupSettings.value(QStringLiteral("video/gpuApi"),
                                                     QStringLiteral("auto")).toString().toLower();
        if (gpuApi == QLatin1String("vulkan"))
            qputenv("CPAP_MPV_GPU", "vulkan");
        else if (gpuApi == QLatin1String("d3d11"))
            qputenv("CPAP_MPV_GPU", "d3d11");
    }

    auto* playerService = new cpap::PlayerService(&app);

    // 效果面后端选择：--vk / --gpu vulkan|d3d11（默认 D3D11）
    {
        const QStringList early = QCoreApplication::arguments();
        if (early.contains(QStringLiteral("--vk")))
            qputenv("CPAP_MPV_GPU", "vulkan");
        const int gpuIndex = early.indexOf(QStringLiteral("--gpu"));
        if (gpuIndex >= 0 && gpuIndex + 1 < early.size())
            qputenv("CPAP_MPV_GPU", early.at(gpuIndex + 1).toUtf8());
    }

    std::unique_ptr<cpap::IVideoPresenter> presenter;
    QObject* videoSource = nullptr;
    bool androidNativeSurface = false;
    bool useNativePipeline = false;

#if defined(CPAP_WITH_NATIVE_PIPELINE)
    // --backend native / --native：使用 FFmpeg + libplacebo 自研管线。
    cpap::backend::NativePlayer* nativePlayer = nullptr;
    bool gpuZeroCopyWanted = false;
#if defined(Q_OS_WIN)
    std::unique_ptr<cpap::pipeline::D3D11Context> d3d11Ctx;
#endif
    {
        if (wantNativeBackend) {
            auto native = std::make_unique<cpap::backend::NativePlayer>();
            nativePlayer = native.get();
#if defined(Q_OS_WIN)
            // QML 里两种视频层都会引用该类型，因此始终注册（即使当前走回读路径）。
            qmlRegisterType<cpap::backend::D3d11VideoItem>("Cpap", 1, 0, "D3d11VideoItem");
            // 零拷贝：我们自己创建 D3D11 设备，同一设备既给 libplacebo 渲染，
            // 也给 Qt 场景图采样（HDR 交换链也在这个后端上）。
            // 现状：需要显式开启（CPAP_GPU_ZEROCOPY=1）——工作线程与 GUI 线程共用
            // 同一 D3D11 设备时仍有卡死，见 doc/17 §6.3 的待办。
            if (qEnvironmentVariableIsSet("CPAP_GPU_ZEROCOPY")
                && !qEnvironmentVariableIsSet("CPAP_FORCE_READBACK")) {
                d3d11Ctx = std::make_unique<cpap::pipeline::D3D11Context>();
                std::string gpuErr;
                if (d3d11Ctx->create(true, &gpuErr)) {
                    nativePlayer->setGpuContext(d3d11Ctx.get(), d3d11Ctx->device());
                    qmlRegisterType<cpap::backend::D3d11VideoItem>("Cpap", 1, 0,
                                                                  "D3d11VideoItem");
                    gpuZeroCopyWanted = true;
                    qInfo("[cpap] GPU 零拷贝启用（%s）", d3d11Ctx->adapterName().c_str());
                } else {
                    qWarning("[cpap] 零拷贝不可用，回落回读路径: %s", gpuErr.c_str());
                    d3d11Ctx.reset();
                }
            }
#endif
            // HDR 直通：显示器在 HDR 模式时，视频以 scRGB 线性 FP16 进入 Qt 的 HDR 交换链。
            // CPAP_FORCE_SDR=1 可强制走 SDR 路径（排查/录制用）。
            nativePlayer->setHdrOutput(cpap::displayHdrActive()
                                       && !qEnvironmentVariableIsSet("CPAP_FORCE_SDR"));
            videoSource = nativePlayer;
            playerService->setBackend(std::move(native), QStringLiteral("native-pipeline"));
            qmlRegisterType<cpap::backend::VideoTextureItem>("Cpap", 1, 0, "VideoTextureItem");
            useNativePipeline = true;

            // 能力声明：场景纹理 + Vulkan 算法面（UI 只读）。
            cpap::pipeline::VideoCaps caps;
            caps.decoder = cpap::pipeline::DecoderKind::FFmpegHw;
            caps.renderer = cpap::pipeline::RendererKind::VulkanPlacebo;
            caps.sink = cpap::pipeline::SinkKind::SceneTexture;
            caps.sceneTexture = true;
            caps.playableOverlay = true;
            caps.hdrToSdrToneMap = true;
            caps.hdrPassthrough = cpap::displayHdrActive();
            caps.scrgb = cpap::displayHdrActive();
            caps.hdr10 = false;
            caps.maxBitDepth = caps.hdrPassthrough ? 16 : 8;
            caps.detail = caps.hdrPassthrough
                ? QStringLiteral("ffmpeg-hw / vulkan+libplacebo / scRGB-FP16")
                : QStringLiteral("ffmpeg-hw / vulkan+libplacebo / SDR");
            playerService->setVideoCaps(caps);
        }
    }
#endif

#ifdef CPAP_WITH_MPV
#ifdef Q_OS_ANDROID
    // 原生视频平面验证：SurfaceView + mpv --wid（GLES 或 Vulkan）
    const QStringList androidArgs = QCoreApplication::arguments();
    const auto hasFlag = [&androidArgs](const QString& flag) {
        for (const QString& arg : androidArgs) {
            if (arg == flag || arg.startsWith(flag + QLatin1Char(':')))
                return true;
        }
        return false;
    };
    // Android 默认走原生视频平面（SurfaceView + 零拷贝）；--fbo 可回退到 FBO。
    const bool wantAndroidSurface = !hasFlag(QStringLiteral("--fbo"));
    bool wantAndroidVulkan = hasFlag(QStringLiteral("--android-vk"))
        || qgetenv("CPAP_MPV_GPU").toLower() == "vulkan";
    if (!wantAndroidVulkan && !hasFlag(QStringLiteral("--android-gles"))
        && cpap::androidVulkanAvailable()) {
        wantAndroidVulkan = true;
    }
    if (wantAndroidSurface) {
        const auto surface = cpap::createAndroidVideoSurface();
        if (surface.wid) {
            auto surfaceMpv = std::make_unique<cpap::MpvPlayer>();
            if (surfaceMpv->isReady()
                && surfaceMpv->initializeAndroidSurface(surface.wid, surface.width,
                                                        surface.height, wantAndroidVulkan)) {
                videoSource = surfaceMpv.get();
                presenter = std::make_unique<cpap::NullVideoPresenter>();
                playerService->setBackend(std::move(surfaceMpv), QStringLiteral("libmpv"));
                androidNativeSurface = true;
            }
        }
    }
#endif

    if (!presenter && !useNativePipeline) {
        auto mpv = std::make_unique<cpap::MpvPlayer>();
        if (mpv->isReady()) {
            videoSource = mpv.get();
#ifdef Q_OS_WIN
            auto mpvPresenter = std::make_unique<cpap::MpvNativeVideoPresenter>();
            qmlRegisterType<cpap::MpvNativeVideoItem>("Cpap", 1, 0, "NativeVideoItem");
#else
            auto mpvPresenter = std::make_unique<cpap::MpvVideoPresenter>();
            qmlRegisterType<cpap::MpvVideoItem>("Cpap", 1, 0, "VideoItem");
#endif
            mpvPresenter->attach(mpv.get());
            presenter = std::move(mpvPresenter);
            playerService->setBackend(std::move(mpv), QStringLiteral("libmpv"));
        }
    }
#endif

    if (!presenter && !useNativePipeline) {
        auto nullPresenter = std::make_unique<cpap::NullVideoPresenter>();
        presenter = std::move(nullPresenter);
        playerService->setBackend(std::make_unique<cpap::NullPlayer>(), QStringLiteral("null"));
    }

#ifdef CPAP_WITH_MPV
    // 进度条缩略图：第二路解码（软件渲染），不影响正在播放的实例
    {
        auto* thumbnailer = new cpap::MpvPreviewThumbnailer(&app);
        QObject::connect(thumbnailer, &cpap::MpvPreviewThumbnailer::frameReady,
                         playerService,
                         [playerService](const QImage& image, qint64 positionMs) {
                             playerService->deliverPreviewFrame(image, positionMs);
                         });
        // 延迟初始化失败时关闭缩略图预览（回退到主实例截图）
        QObject::connect(thumbnailer, &cpap::MpvPreviewThumbnailer::availabilityChanged,
                         playerService,
                         [playerService, thumbnailer](bool available) {
                             if (!available) playerService->setPreviewBackend(false, {}, {});
                         });
        playerService->setPreviewBackend(
            thumbnailer->available(),
            [thumbnailer](const QString& path) { thumbnailer->openFile(path); },
            [thumbnailer](qint64 positionMs, bool exact) {
                thumbnailer->requestFrame(positionMs, exact);
            });
    }
#endif

    cpap::InputRouter inputRouter;
    cpap::AppController controller(playerService, &inputRouter);

    cpap::RemoteControl remoteControl;
    app.installEventFilter(&remoteControl);
    QObject::connect(&remoteControl, &cpap::RemoteControl::lockedChanged,
                     &controller, [&controller, &remoteControl] {
        controller.setRemoteControlled(remoteControl.locked());
    });
    QObject::connect(&remoteControl, &cpap::RemoteControl::forceUnlocked,
                     &controller, [&controller] {
        controller.showToast(QStringLiteral("已强制解除远程控制"));
    });

    controller.setVideoPresenter(presenter.get());
    controller.setVideoSource(videoSource);
    controller.setNativeSurfaceMode(androidNativeSurface);

    // 声明后端能力（契约见 doc/17-pipeline-architecture.md §5）：
    // UI 只据此决定「浮层用什么载体」，不改变布局与交互。
    if (!useNativePipeline) {
        cpap::pipeline::VideoCaps caps;
        caps.decoder = cpap::pipeline::DecoderKind::EngineInternal;
        caps.renderer = cpap::pipeline::RendererKind::EngineInternal;
        caps.nativeSurface = androidNativeSurface;
        caps.sceneTexture = !androidNativeSurface;
        caps.sink = caps.nativeSurface ? cpap::pipeline::SinkKind::NativeSurface
                                       : cpap::pipeline::SinkKind::SceneTexture;
        caps.hdrPassthrough = caps.nativeSurface;   // 原生平面由引擎自建 HDR 交换链
        caps.playableOverlay = caps.sceneTexture;   // 只有场景纹理才能被 QML 覆盖
        caps.detail = caps.nativeSurface
            ? QStringLiteral("libmpv / gpu-next / native-surface")
            : QStringLiteral("libmpv / libmpv-render / scene-texture");
        playerService->setVideoCaps(caps);
    }

    // 平台文件选择器（Android SAF）结果 → 播放
    cpap::setSystemFilePickedHandler([&controller](const QString& uri) {
        controller.openUrl(QUrl(uri));
    });

    controller.setNativePipeline(useNativePipeline);
    controller.setGpuZeroCopy(gpuZeroCopyWanted);

#ifdef CPAP_WITH_SDL3
    auto* gamepad = new cpap::Sdl3GamepadSource(&app);
    gamepad->setSink(&inputRouter);
    if (!gamepad->start()) {
        qWarning() << "[cpap] SDL3 gamepad init failed";
    }
#endif

    qmlRegisterUncreatableType<cpap::PlayerService>("Cpap", 1, 0, "PlayerService",
                                                    QStringLiteral("由 AppController 提供"));
    qmlRegisterUncreatableType<cpap::AppController>("Cpap", 1, 0, "AppController",
                                                    QStringLiteral("由 main 提供"));
    qmlRegisterUncreatableType<cpap::SettingsStore>("Cpap", 1, 0, "SettingsStore",
                                                    QStringLiteral("由 AppController 提供"));
    qmlRegisterType<cpap::InputScope>("Cpap", 1, 0, "InputScope");

    QQmlApplicationEngine engine;
#if defined(CPAP_WITH_NATIVE_PIPELINE)
    // 零拷贝：把我们的 D3D11 设备交给 Qt 场景图（必须与视频纹理同一设备）。
    if (nativePlayer && d3d11Ctx) {
        QObject::connect(
            &engine, &QQmlApplicationEngine::objectCreated, &app,
            [&d3d11Ctx](QObject* obj, const QUrl&) {
                auto* window = qobject_cast<QQuickWindow*>(obj);
                if (!window || !d3d11Ctx)
                    return;
                window->setGraphicsDevice(QQuickGraphicsDevice::fromDeviceAndContext(
                    d3d11Ctx->device(), d3d11Ctx->deviceContext()));
                qInfo("[cpap] Qt 场景图使用我们的 D3D11 设备（零拷贝）");
            },
            Qt::DirectConnection);
    }
#endif
    // 进度条缩略图：image://preview/thumb?<revision>
    struct PreviewImageProvider : QQuickImageProvider {
        explicit PreviewImageProvider(cpap::PlayerService* service)
            : QQuickImageProvider(QQuickImageProvider::Image), service_(service) {}
        QImage requestImage(const QString&, QSize* size, const QSize&) override {
            const QImage image = service_ ? service_->previewFrame() : QImage();
            if (size) *size = image.size();
            return image;
        }
        cpap::PlayerService* service_ = nullptr;
    };
    engine.addImageProvider(QStringLiteral("preview"),
                            new PreviewImageProvider(playerService));
    // 便携部署：Qt QML 模块与 exe 同级（windeployqt 的 qml/ 目录）。
    // 不依赖 qt.conf，避免覆盖 Qt 默认插件搜索路径（测试需要 offscreen 插件）。
    engine.addImportPath(QCoreApplication::applicationDirPath() + QStringLiteral("/qml"));
    engine.rootContext()->setContextProperty(QStringLiteral("app"), &controller);
#if defined(CPAP_WITH_NATIVE_PIPELINE)
    // 视频帧源：QML 视频层在 onCompleted 里连接 frameReady（避免 Loader 延迟实例化）。
    if (nativePlayer) {
        engine.rootContext()->setContextProperty(QStringLiteral("nativeVideo"), nativePlayer);
    }
#endif
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 1;

    if (auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
        inputRouter.install(window);
        // 无边框窗口套上系统风格的细边框（与设置等系统对话框一致）
        if (cpap::hasDesktopWindowChrome()) {
            cpap::applyNativeWindowFrame(window);
        }
    }

    std::unique_ptr<cpap::HttpInputServer> remoteServer;
    if (remoteInputEnabled) {
        if (remoteToken.isEmpty()) {
            const quint64 a = QRandomGenerator::system()->generate64();
            const quint64 b = QRandomGenerator::system()->generate64();
            remoteToken = QString::fromLatin1(
                QByteArray::number(a, 16).rightJustified(16, '0')
                + QByteArray::number(b, 16).rightJustified(16, '0'));
        }
        if (auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
            remoteServer = std::make_unique<cpap::HttpInputServer>(
                &inputRouter, &controller, &remoteControl, window);
            QString error;
            if (!remoteServer->start(remotePort, remoteToken, remoteBind, &error)) {
                qWarning().noquote() << "[cpap] remote input failed:" << error;
            } else {
                qInfo().noquote()
                    << QStringLiteral("[cpap] remote input: http://%1:%2/v1 (token: %3)")
                           .arg(remoteBind).arg(static_cast<int>(remotePort)).arg(remoteToken);
                controller.showToast(QStringLiteral("远程输入已启用"));
            }
        }
    }

    // 便于自动化冒烟测试：cpap_app.exe <media>
    const QStringList args = QCoreApplication::arguments();
    QString mediaPath;
    for (int i = 1; i < args.size(); ++i) {
        QString arg = args.at(i);
        // 带值的诊断参数：跳过其值，避免被误当成媒体路径（如 --size 1280x800）
        if (arg == QLatin1String("--size") || arg == QLatin1String("--grab")
            || arg == QLatin1String("--gpu") || arg == QLatin1String("--backend")
            || arg == QLatin1String("--remote-port")
            || arg == QLatin1String("--remote-token")) {
            ++i;
            continue;
        }
        // --android-surface:<path> / --android-vk:<path>
        if (arg.startsWith(QStringLiteral("--android-surface:")))
            arg = arg.mid(QStringLiteral("--android-surface:").size());
        else if (arg.startsWith(QStringLiteral("--android-vk:")))
            arg = arg.mid(QStringLiteral("--android-vk:").size());
        else if (arg.startsWith(QStringLiteral("--android-gles:")))
            arg = arg.mid(QStringLiteral("--android-gles:").size());
        else if (arg.startsWith(QStringLiteral("--fbo:")))
            arg = arg.mid(QStringLiteral("--fbo:").size());
        else if (arg.startsWith(QLatin1Char('-')))
            continue;
        if (!arg.isEmpty()) { mediaPath = arg; break; }
    }
    if (!mediaPath.isEmpty()) {
        const QUrl url = mediaPath.contains(QStringLiteral("://"))
            ? QUrl(mediaPath)
            : QUrl::fromLocalFile(QFileInfo(mediaPath).absoluteFilePath());
        controller.openUrl(url);
    }
    if (args.contains(QStringLiteral("--options"))) {
        QTimer::singleShot(600, &controller, [&controller] { controller.requestOptions(); });
    }
    if (args.contains(QStringLiteral("--open-url"))) {
        QTimer::singleShot(600, &controller, [&controller] { controller.requestOpenUrl(); });
    }
    if (args.contains(QStringLiteral("--pick"))) {
        QTimer::singleShot(800, &controller, [&controller] { controller.requestOpenFile(); });
    }
    if (args.contains(QStringLiteral("--options-video"))) {
        // 选项树中的“播放 → 输出”页
        QTimer::singleShot(600, &controller, [&controller] { controller.requestOptionsAt(10); });
    }
    if (args.contains(QStringLiteral("--fullscreen"))) {
        QTimer::singleShot(800, &controller, [&controller] { controller.toggleFullscreen(); });
    }
    // 诊断：按指定尺寸摆放窗口（验证手机竖屏/横屏布局）
    const int sizeIndex = args.indexOf(QStringLiteral("--size"));
    if (sizeIndex >= 0 && sizeIndex + 1 < args.size()) {
        const QString spec = args.at(sizeIndex + 1);
        const QStringList parts = spec.split(QLatin1Char('x'));
        if (parts.size() == 2 && parts[0].toInt() > 0 && parts[1].toInt() > 0) {
            const int w = parts[0].toInt();
            const int h = parts[1].toInt();
            QTimer::singleShot(300, &engine, [&engine, &controller, w, h] {
                if (auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
                    win->setMinimumSize(QSize(0, 0));
                    win->resize(w, h);
                }
                if (w < 720)
                    controller.setSidePanelVisible(false);
            });
        }
    }
    if (args.contains(QStringLiteral("--maximize"))) {
        QTimer::singleShot(800, &engine, [&engine] {
            if (auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().first()))
                QMetaObject::invokeMethod(w, "toggleMaximize");
        });
    }

    // 诊断：把 Qt 场景渲染成 PNG（原生视频子窗口不在其中）
    const int grabIndex = args.indexOf(QStringLiteral("--grab"));
    if (grabIndex >= 0 && grabIndex + 1 < args.size()) {
        const QString path = args.at(grabIndex + 1);
        QTimer::singleShot(2000, &app, [&engine, path] {
            if (auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
                const QImage image = w->grabWindow();
                if (!image.save(path)) {
                    qWarning() << "[cpap] grab failed" << path;
                } else {
                    qInfo() << "[cpap] grabbed" << path << image.size();
                }
            }
        });
    }

    return app.exec();
}








