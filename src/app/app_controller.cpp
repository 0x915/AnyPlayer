// SPDX-License-Identifier: LGPL-2.1-or-later
#include "app_controller.h"

#include "cpap/input/input_router.h"
#include "cpap/player/player_service.h"
#include "cpap/player/video_presenter.h"

#include <QCoreApplication>
#include <QDebug>
#include <QGuiApplication>
#include <QStyleHints>
#include <QTimer>

#include <algorithm>

namespace cpap {

AppController::AppController(PlayerService* player, InputRouter* router, QObject* parent)
    : QObject(parent), player_(player), router_(router) {
    if (router_) {
        QObject::connect(router_, &InputRouter::actionTriggered, this, [this](int action) {
            handleAction(static_cast<ActionId>(action));
        });
        QObject::connect(router_, &InputRouter::deviceProfileChanged, this, [this] {
            refreshProfile();
        });
        QObject::connect(router_, &InputRouter::deviceUsed, this, [this](int device) {
            const bool keyboardOrPad = device == static_cast<int>(DeviceClass::Keyboard)
                || device == static_cast<int>(DeviceClass::Gamepad);
            if (focusVisible_ != keyboardOrPad) {
                focusVisible_ = keyboardOrPad;
                emit focusVisibleChanged();
            }
        });
        QObject::connect(router_, &InputRouter::activity, this, [this] {
            showControls();
            emit userActivity();
        });
    }
    refreshProfile();
}

void AppController::setVideoPresenter(IVideoPresenter* presenter) {
    presenter_ = presenter;
    videoAvailable_ = presenter_ && presenter_->available();
}

void AppController::setVideoSource(QObject* source) {
    if (videoSource_ == source) return;
    videoSource_ = source;
    emit videoSourceChanged();
}

void AppController::refreshProfile() {
    emit deviceProfileChanged();
}

bool AppController::hasTouch() const {
    return router_ && router_->profile().hasTouch;
}
bool AppController::hasPointer() const {
    return router_ && router_->profile().hasPointer;
}
bool AppController::hasGamepad() const {
    return router_ && router_->profile().hasGamepad;
}

QString AppController::gamepadKind() const {
    if (!router_) return QStringLiteral("generic");
    switch (router_->profile().gamepadType) {
    case GamepadType::Xbox: return QStringLiteral("xbox");
    case GamepadType::PlayStation: return QStringLiteral("playstation");
    case GamepadType::Nintendo: return QStringLiteral("nintendo");
    default: return QStringLiteral("generic");
    }
}

QString AppController::backendName() const {
    return player_ ? player_->backendName() : QStringLiteral("none");
}

bool AppController::reduceMotion() const {
    // Qt 6.8 未提供跨平台“减少动效”查询；v0.1 恒为 false。
    // 接入后由平台适配器上报，业务层无平台判断（见 doc/09 §9）。
    return false;
}

void AppController::openUrl(const QUrl& url) {
    if (!player_) return;
    qInfo() << "[cpap] open" << url.toString() << "backend=" << player_->backendName();
    player_->open(url);
    setScreen(QStringLiteral("player"));
    showControls();
}

void AppController::requestScreen(const QString& name) {
    setScreen(name);
}

void AppController::setScreen(const QString& name) {
    if (screen_ == name) return;
    screen_ = name;
    if (router_) {
        if (name == QStringLiteral("player")) {
            router_->contexts().push(ContextId::Player);
            router_->contexts().push(controlsVisible_ ? ContextId::PlayerControlsVisible
                                                      : ContextId::PlayerControlsHidden);
        } else {
            router_->contexts().pop(ContextId::PlayerControlsVisible);
            router_->contexts().pop(ContextId::PlayerControlsHidden);
            router_->contexts().pop(ContextId::Player);
        }
    }
    emit screenChanged();
}

void AppController::toggleFullscreen() {
    setFullscreenInternal(!fullscreen_);
}

void AppController::exitFullscreen() {
    setFullscreenInternal(false);
}

void AppController::setFullscreenInternal(bool value) {
    if (fullscreen_ == value) return;
    fullscreen_ = value;
    emit fullscreenChanged();
}

void AppController::toggleControls() {
    setControlsVisible(!controlsVisible_);
}

void AppController::showControls() {
    if (!controlsVisible_) setControlsVisible(true);
}

void AppController::setControlsVisible(bool visible) {
    if (controlsVisible_ == visible) return;
    controlsVisible_ = visible;
    if (router_) {
        if (visible) {
            router_->contexts().pop(ContextId::PlayerControlsHidden);
            router_->contexts().push(ContextId::PlayerControlsVisible);
        } else {
            router_->contexts().pop(ContextId::PlayerControlsVisible);
            router_->contexts().push(ContextId::PlayerControlsHidden);
        }
    }
    emit controlsVisibleChanged();
}

void AppController::openContextMenu() {
    if (contextMenuOpen_) return;
    contextMenuOpen_ = true;
    if (router_) router_->contexts().push(ContextId::Dialog);
    emit contextMenuOpenChanged();
}

void AppController::closeContextMenu() {
    if (!contextMenuOpen_) return;
    contextMenuOpen_ = false;
    if (router_) router_->contexts().pop(ContextId::Dialog);
    emit contextMenuOpenChanged();
}

void AppController::showToast(const QString& text) {
    toast_ = text;
    emit toastChanged();
    QTimer::singleShot(2000, this, [this, text] {
        if (toast_ == text) {
            toast_.clear();
            emit toastChanged();
        }
    });
}

void AppController::setVideoRect(qreal x, qreal y, qreal w, qreal h) {
    updateVideoGeometry(x, y, w, h);
}

void AppController::updateVideoGeometry(qreal x, qreal y, qreal w, qreal h) {
    if (router_) router_->setVideoRect(QRectF(x, y, w, h));
}

void AppController::setTextInputActive(bool active) {
    if (!router_) return;
    if (active) {
        router_->contexts().push(ContextId::TextInput);
    } else {
        router_->contexts().pop(ContextId::TextInput);
    }
}

void AppController::setDialogOpen(bool open) {
    if (!router_) return;
    if (open) {
        router_->contexts().push(ContextId::Dialog);
    } else {
        router_->contexts().pop(ContextId::Dialog);
    }
}

void AppController::quit() {
    QCoreApplication::quit();
}

void AppController::requestOpenFile() {
    emit openFileRequested();
}

void AppController::requestOpenUrl() {
    emit openUrlRequested();
}

void AppController::back() {
    if (contextMenuOpen_) {
        closeContextMenu();
        return;
    }
    if (router_ && router_->contexts().contains(ContextId::TextInput)) {
        router_->contexts().pop(ContextId::TextInput);
    }
    if (fullscreen_) {
        exitFullscreen();
        return;
    }
    if (screen_ != QStringLiteral("home")) {
        setScreen(QStringLiteral("home"));
    }
}

void AppController::handleAction(ActionId action) {
    if (!player_) return;

    PlayerStatus status = player_->status();

    switch (action) {
    case ActionId::AppQuit:
        quit();
        break;
    case ActionId::AppOpen:
        emit openFileRequested();
        break;
    case ActionId::AppSettings:
        setScreen(QStringLiteral("settings"));
        break;
    case ActionId::AppAbout:
        setScreen(QStringLiteral("about"));
        break;
    case ActionId::AppFullscreen:
        toggleFullscreen();
        break;

    case ActionId::PlaybackToggle:
        player_->togglePause();
        showControls();
        break;
    case ActionId::PlaybackStop:
        player_->stop();
        setScreen(QStringLiteral("home"));
        break;
    case ActionId::PlaybackSeekBackSmall:
        player_->seekBy(-5000);
        showToast(tr("−5 秒"));
        break;
    case ActionId::PlaybackSeekFwdSmall:
        player_->seekBy(5000);
        showToast(tr("+5 秒"));
        break;
    case ActionId::PlaybackSeekBackLarge:
        player_->seekBy(-30000);
        showToast(tr("−30 秒"));
        break;
    case ActionId::PlaybackSeekFwdLarge:
        player_->seekBy(30000);
        showToast(tr("+30 秒"));
        break;
    case ActionId::PlaybackVolumeUp:
        player_->setVolume(std::min(100.0, status.volume + 5.0));
        showToast(tr("音量 %1%").arg(static_cast<int>(std::min(100.0, status.volume + 5.0))));
        break;
    case ActionId::PlaybackVolumeDown:
        player_->setVolume(std::max(0.0, status.volume - 5.0));
        showToast(tr("音量 %1%").arg(static_cast<int>(std::max(0.0, status.volume - 5.0))));
        break;
    case ActionId::PlaybackMute:
        player_->setMuted(!status.muted);
        showToast(status.muted ? tr("已取消静音") : tr("已静音"));
        break;
    case ActionId::PlaybackSpeedUp:
        player_->setSpeed(std::min(4.0, status.speed + 0.25));
        showToast(tr("速度 %1x").arg(player_->speed(), 0, 'f', 2));
        break;
    case ActionId::PlaybackSpeedDown:
        player_->setSpeed(std::max(0.25, status.speed - 0.25));
        showToast(tr("速度 %1x").arg(player_->speed(), 0, 'f', 2));
        break;

    case ActionId::TrackNextAudio:
        player_->cycleAudioTrack();
        break;
    case ActionId::TrackNextSubtitle:
        player_->cycleSubtitleTrack();
        break;
    case ActionId::TrackToggleSubtitle:
        player_->toggleSubtitle();
        break;

    case ActionId::UiBack:
        back();
        break;
    case ActionId::UiConfirm:
        emit confirmRequested();
        break;
    case ActionId::UiToggleControls:
        toggleControls();
        break;
    case ActionId::UiContextMenu:
        openContextMenu();
        break;
    case ActionId::UiFocusNext:
        emit focusMoveRequested(1);
        break;
    case ActionId::UiFocusPrev:
        emit focusMoveRequested(-1);
        break;
    case ActionId::UiFocusUp:
        emit focusMoveRequested(-1);
        break;
    case ActionId::UiFocusDown:
        emit focusMoveRequested(1);
        break;
    case ActionId::None:
        break;
    }
}

} // namespace cpap
