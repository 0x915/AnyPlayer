// SPDX-License-Identifier: LGPL-2.1-or-later
#include "app_controller.h"
#include "crash_handler.h"
#include "file_list_model.h"
#include "file_places_model.h"
#include "screen_capture.h"
#include "ui_property.h"
#include "platform/platform.h"

#include "cpap/backend/null/null_player.h"
#include "cpap/core/log.h"
#include "cpap/input/input_router.h"
#include "cpap/input/input_scope.h"
#include "cpap/pipeline/net_file.h"
#include "cpap/player/player_service.h"

#include "remote/http_input_server.h"
#include "remote/remote_control.h"

#if defined(CPAP_WITH_NATIVE_PIPELINE)
#include "backend/native/native_player.h"
#include "backend/native/preview_thumbnailer.h"
#endif

#ifdef CPAP_WITH_SDL3
#include "cpap/input/sdl3/sdl3_gamepad_source.h"
#endif

#include <QDebug>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QUrl>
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
    // 崩溃一律打到命令行（并写日志），不弹 Windows 错误报告/调试器对话框。
    cpap::installCrashHandler();

    // 高分屏：允许 125% / 150% / 175% 等分数缩放，窗口与原生视频子窗口按 DPR 换算
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    // 调试/验证用：--ui-scale=1.75 覆盖系统缩放（在 QGuiApplication 构造前设 QT_SCALE_FACTOR，
    // 整个界面按该倍率渲染，devicePixelRatio 也随之改变）。
    // 也可以在运行时用 POST /v1/scale 修改“生效的缩放值”来验证尺寸持久化换算。
    for (int i = 1; i < argc; ++i) {
        QString arg = QString::fromLocal8Bit(argv[i]);
        QString value;
        if (arg == QLatin1String("--ui-scale") && i + 1 < argc)
            value = QString::fromLocal8Bit(argv[++i]);
        else if (arg.startsWith(QLatin1String("--ui-scale=")))
            value = arg.mid(11);
        if (value.isEmpty())
            continue;
        bool ok = false;
        const double scale = value.toDouble(&ok);
        if (ok && scale > 0.1 && scale < 8.0) {
            qputenv("QT_SCALE_FACTOR", value.toLatin1());
            qInfo("[cpap] UI 缩放覆盖为 %s（QT_SCALE_FACTOR）", qPrintable(value));
        }
    }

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

    // 自带网络客户端的 HTTPS CA 证书包（运行库里随 exe 分发）。
    cpap::net::setCaBundle(
        (QCoreApplication::applicationDirPath() + QStringLiteral("/cacert.pem")).toStdString());

    // 发行版没有控制台，日志默认写文件，便于用户回报“CPU 高/画面异常”一类问题。
    // 目录由平台类给出（各平台的应用数据目录不同）。
    {
        const QString dir = cpap::platform().logDirectory();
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

    // 渲染接口（Qt 场景图 RHI 后端）：不指定时由平台决定（Windows → D3D11），
    // `--rhi=vulkan` 可强制换后端（注意：Vulkan 下视频零拷贝会回落 CPU 回读）。
    // 环境变量 QSG_RHI_BACKEND 仍然有效，命令行优先级更高。
    {
        const QStringList args = QCoreApplication::arguments();
        for (int i = 0; i < args.size(); ++i) {
            const QString& arg = args.at(i);
            QString value;
            if (arg == QLatin1String("--rhi") && i + 1 < args.size())
                value = args.at(++i);
            else if (arg.startsWith(QLatin1String("--rhi=")))
                value = arg.mid(6);
            if (value.isEmpty())
                continue;

            const QString name = value.trimmed().toLower();
            QByteArray backend;
            if (name == QLatin1String("d3d11") || name == QLatin1String("d3d"))
                backend = "d3d11";
            else if (name == QLatin1String("d3d12"))
                backend = "d3d12";
            else if (name == QLatin1String("vulkan") || name == QLatin1String("vk"))
                backend = "vulkan";
            else if (name == QLatin1String("opengl") || name == QLatin1String("gl")
                     || name == QLatin1String("gles2"))
                backend = "opengl";
            else if (name == QLatin1String("metal"))
                backend = "metal";
            else if (name == QLatin1String("null"))
                backend = "null";
            else if (name == QLatin1String("auto") || name == QLatin1String("default"))
                backend = QByteArray();   // 交回平台默认
            else
                qWarning() << "[cpap] 未知的 --rhi 取值" << value
                           << "（可用：auto / d3d11 / d3d12 / vulkan / opengl）";

            if (!backend.isEmpty()) {
                qputenv("QSG_RHI_BACKEND", backend);
                qInfo() << "[cpap] 渲染接口：" << backend.constData() << "（命令行指定）";
            } else if (name == QLatin1String("auto") || name == QLatin1String("default")) {
                qunsetenv("QSG_RHI_BACKEND");
                qInfo() << "[cpap] 渲染接口：平台默认（auto）";
            }
            break;
        }
    }

    // 渲染后端/HDR 交换链/alpha 缓冲/JVM 注册：全部由平台类负责，
    // 共享代码里不出现任何平台判断。
    cpap::platform().configureGraphics();
    cpap::platform().registerRuntime();
    {
        const QStringList earlyArgs = QCoreApplication::arguments();
        const int idx = earlyArgs.indexOf(QStringLiteral("--backend"));
        if (idx >= 0 && idx + 1 < earlyArgs.size()
            && earlyArgs.at(idx + 1).compare(QStringLiteral("native"), Qt::CaseInsensitive) != 0) {
            qWarning() << "[cpap] 已移除 libmpv 后端，忽略 --backend"
                       << earlyArgs.at(idx + 1);
        }
    }

    // 统一控件外观，避免三平台样式分叉。
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    // 渲染 API 设置（重启生效）：auto / vulkan / d3d11。
    // 命令行 --vk / --gpu 可覆盖（仅影响需要选择物理设备的平台路径）。
    auto* playerService = new cpap::PlayerService(&app);

    bool useNativePipeline = false;
    bool gpuZeroCopyWanted = false;

#if defined(CPAP_WITH_NATIVE_PIPELINE)
    // NativePipeline（FFmpeg + libplacebo/Vulkan）是唯一后端。
    cpap::backend::NativePlayer* nativePlayer = nullptr;
    {
        auto native = std::make_unique<cpap::backend::NativePlayer>();
        nativePlayer = native.get();
        // 零拷贝：播放器在首个渲染拍里取 Qt 的图形设备建 GPU 上下文，
        // 渲染结果直接作为纹理给场景图采样。平台不支持时自动走回读；
        // CPAP_FORCE_READBACK=1 也可强制回读路径（排查用）。
        if (cpap::platform().supportsVideoZeroCopy()
            && !qEnvironmentVariableIsSet("CPAP_FORCE_READBACK")) {
            nativePlayer->enableZeroCopy(true);
            gpuZeroCopyWanted = true;
        }
        // HDR 直通：显示器在 HDR 模式时，视频以 scRGB 线性 FP16 进入 Qt 的 HDR 交换链。
        // CPAP_FORCE_SDR=1 可强制走 SDR 路径（排查/录制用）。
        nativePlayer->setHdrOutput(cpap::platform().displayHdrActive()
                                   && !qEnvironmentVariableIsSet("CPAP_FORCE_SDR"));
        playerService->setBackend(std::move(native), QStringLiteral("native-pipeline"));
        useNativePipeline = true;

        const bool hdrPassthrough = cpap::platform().displayHdrActive();

        // 能力声明：场景纹理 + Vulkan 算法面（UI 只读）。
        cpap::pipeline::VideoCaps caps;
        caps.decoder = cpap::pipeline::DecoderKind::FFmpegHw;
        caps.renderer = cpap::pipeline::RendererKind::VulkanPlacebo;
        caps.sink = cpap::pipeline::SinkKind::SceneTexture;
        caps.sceneTexture = true;
        caps.playableOverlay = true;
        caps.hdrToSdrToneMap = true;
        caps.hdrPassthrough = hdrPassthrough;
        caps.scrgb = hdrPassthrough;
        caps.hdr10 = false;
        caps.maxBitDepth = caps.hdrPassthrough ? 16 : 8;
        caps.detail = caps.hdrPassthrough
            ? QStringLiteral("ffmpeg-hw / vulkan+libplacebo / scRGB-FP16")
            : QStringLiteral("ffmpeg-hw / vulkan+libplacebo / SDR");
        playerService->setVideoCaps(caps);
    }
#endif

    if (!useNativePipeline) {
        // 依赖不完整（未构建 NativePipeline）时退化为空后端：界面照常可用，只是不出画面。
        playerService->setBackend(std::make_unique<cpap::NullPlayer>(), QStringLiteral("null"));
    }

#if defined(CPAP_WITH_NATIVE_PIPELINE)
    // 进度条缩略图：独立的第二路软解线程（不占用主播放的解码/GPU 资源）。
    auto* thumbnailer = new cpap::backend::PreviewThumbnailer(&app);
    QObject::connect(thumbnailer, &cpap::backend::PreviewThumbnailer::frameReady, playerService,
                     [playerService](const QImage& image, qint64 positionMs) {
                         playerService->deliverPreviewFrame(image, positionMs);
                     });
    QObject::connect(thumbnailer, &cpap::backend::PreviewThumbnailer::availabilityChanged,
                     playerService, [playerService](bool available) {
                         playerService->setPreviewAvailable(available);
                     });
    playerService->setPreviewBackend(
        true, [thumbnailer](const QString& path) { thumbnailer->openFile(path); },
        [thumbnailer](qint64 positionMs, bool exact, int pixelHeight) {
            thumbnailer->requestFrame(positionMs, exact, pixelHeight);
        });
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

    // 平台文件选择器（Android SAF）结果 → 播放
    cpap::platform().setSystemFilePickedHandler([&controller](const QString& uri) {
        controller.openUrl(QUrl(uri));
    });

    controller.setNativePipeline(useNativePipeline);
    controller.setGpuZeroCopy(gpuZeroCopyWanted);
#if defined(CPAP_WITH_NATIVE_PIPELINE)
    // 零拷贝不可用时（当前需渲染线程内渲染）让 UI 切回回读路径。
    if (nativePlayer) {
        QObject::connect(nativePlayer, &cpap::backend::NativePlayer::zeroCopyUnavailable,
                         &controller, [&controller]() { controller.setGpuZeroCopy(false); });
    }
#endif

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
    qmlRegisterUncreatableType<cpap::ui::UiProperties>("Cpap", 1, 0, "UiProperties",
                                                       QStringLiteral("由 AppController 提供"));
    qmlRegisterUncreatableType<cpap::ui::UiValueBase>("Cpap", 1, 0, "UiValue",
                                                      QStringLiteral("由 UiProperties 提供"));
    qmlRegisterUncreatableType<cpap::TranslationManager>("Cpap", 1, 0, "TranslationManager",
                                                         QStringLiteral("由 AppController 提供"));
    qmlRegisterType<cpap::InputScope>("Cpap", 1, 0, "InputScope");
    // 文件管理器薄模型（doc/20 §5）：QML 里每个文件浏览器各持一份。
    qmlRegisterType<cpap::files::FileListModel>("Cpap.Files", 1, 0, "FileListModel");
    qmlRegisterType<cpap::files::FilePlacesModel>("Cpap.Files", 1, 0, "FilePlacesModel");
    // 平台提供的 QML 类型（视频输出项：零拷贝/回读由平台实现决定）
    cpap::platform().registerQmlTypes();

    QQmlApplicationEngine engine;
    // 主题单例（theme/Mpc.qml）注册成 Mpc：QML 里仍是 `Mpc.bg` / `Mpc.lin(...)`，
    // 但颜色变成响应式属性——改 UI 白点设置能实时生效。
    qmlRegisterSingletonType(QUrl(QStringLiteral("qrc:/qml/theme/Mpc.qml")),
                             "Cpap.Theme", 1, 0, "Mpc");
#if defined(CPAP_WITH_NATIVE_PIPELINE)
    // 零拷贝：把窗口交给播放器，让它在首个渲染拍里用 Qt 的 D3D11 设备建 GPU 上下文。
    if (nativePlayer) {
        QObject::connect(
            &engine, &QQmlApplicationEngine::objectCreated, &app,
            [nativePlayer](QObject* obj, const QUrl&) {
                if (auto* window = qobject_cast<QQuickWindow*>(obj))
                    nativePlayer->setRenderWindow(window);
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
    // 语言切换后 QML 里的 qsTr() 需要重新求值
    QObject::connect(controller.i18n(), &cpap::TranslationManager::languageChanged,
                     &engine, &QQmlEngine::retranslate);

    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 1;

    if (auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
        inputRouter.install(window);
        // 无边框窗口套上系统风格的细边框（与设置等系统对话框一致）。
        if (cpap::platform().hasDesktopWindowChrome()) {
            cpap::platform().applyNativeWindowFrame(window);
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

    // 诊断：把窗口当前帧（含 HDR 交换链）保存成 PNG。
    // grabWindow() 在 scRGB(HDR) 交换链上会把 FP16 数据当 8 位解释，必须用
    // HDR 感知的回读（见 app/screen_capture.*）。fp16 线性原始数据另存为 .pfm。
    const int grabIndex = args.indexOf(QStringLiteral("--grab"));
    if (grabIndex >= 0 && grabIndex + 1 < args.size()) {
        const QString path = args.at(grabIndex + 1);
        const bool quitWhenDone = args.contains(QStringLiteral("--grab-exit"));
        QTimer::singleShot(2000, &app, [&engine, &app, path, quitWhenDone] {
            auto* w = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
            if (!w) {
                qWarning() << "[cpap] grab: no window";
                if (quitWhenDone) app.quit();
                return;
            }
            const cpap::WindowCapture cap = cpap::grabWindowHdrAware(w);
            qInfo().noquote() << "[cpap] capture\n" + cpap::describeCapture(cap);
            if (!cap.ok || !cap.image.save(path)) {
                qWarning() << "[cpap] grab failed" << path << cap.error;
            } else {
                qInfo() << "[cpap] grabbed" << path << cap.image.size();
                if (cap.hasLinear()) {
                    QString pfm = path;
                    const int dot = pfm.lastIndexOf(QLatin1Char('.'));
                    if (dot > 0)
                        pfm.truncate(dot);
                    pfm += QStringLiteral(".pfm");
                    if (cpap::writeLinearPfm(cap, pfm))
                        qInfo() << "[cpap] linear dump" << pfm;
                    else
                        qWarning() << "[cpap] linear dump failed" << pfm;
                }
            }
            if (quitWhenDone) app.quit();
        });
    }

    return app.exec();
}










