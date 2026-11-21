// SPDX-License-Identifier: LGPL-2.1-or-later
#include "app_controller.h"

#include "cpap/backend/null/null_player.h"
#include "cpap/backend/null/null_video_presenter.h"
#include "cpap/input/input_router.h"
#include "cpap/player/player_service.h"

#ifdef CPAP_WITH_MPV
#include "cpap/backend/mpv/mpv_player.h"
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

#include <QDebug>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QTimer>
#include <QtQml>

#include <memory>

#ifndef CPAP_VERSION
#define CPAP_VERSION "0.1.0"
#endif

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("cpAnyPlayer"));
    app.setApplicationDisplayName(QStringLiteral("cpAnyPlayer"));
    app.setOrganizationName(QStringLiteral("cpap"));
    app.setApplicationVersion(QStringLiteral(CPAP_VERSION));
    app.setWindowIcon(QIcon(QStringLiteral(":/app.png")));

    // mpv render API 只支持 OpenGL：必须在任何窗口创建前设置。
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);

    // 统一控件外观，避免三平台样式分叉。
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    auto* playerService = new cpap::PlayerService(&app);

    std::unique_ptr<cpap::IVideoPresenter> presenter;
    QObject* videoSource = nullptr;

#ifdef CPAP_WITH_MPV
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
#endif

    if (!presenter) {
        auto nullPresenter = std::make_unique<cpap::NullVideoPresenter>();
        presenter = std::move(nullPresenter);
        playerService->setBackend(std::make_unique<cpap::NullPlayer>(), QStringLiteral("null"));
    }

    cpap::InputRouter inputRouter;
    cpap::AppController controller(playerService, &inputRouter);
    controller.setVideoPresenter(presenter.get());
    controller.setVideoSource(videoSource);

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

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("app"), &controller);
    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 1;

    if (auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
        inputRouter.install(window);
    }

    // 便于自动化冒烟测试：cpap_app.exe <media>
    const QStringList args = QCoreApplication::arguments();
    if (args.size() > 1) {
        const QString path = QString::fromLocal8Bit(argv[1]);
        if (!path.startsWith(QLatin1Char('-'))) {
            const QUrl url = QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath());
            controller.openUrl(url);
        }
    }
    if (args.contains(QStringLiteral("--options"))) {
        QTimer::singleShot(600, &controller, [&controller] { controller.requestOptions(); });
    }
    if (args.contains(QStringLiteral("--options-video"))) {
        QTimer::singleShot(600, &controller, [&controller] { controller.requestOptionsAt(1); });
    }
    if (args.contains(QStringLiteral("--fullscreen"))) {
        QTimer::singleShot(800, &controller, [&controller] { controller.toggleFullscreen(); });
    }

    return app.exec();
}
