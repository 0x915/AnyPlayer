// SPDX-License-Identifier: LGPL-2.1-or-later
// 应用控制器：把动作、屏幕状态、设备能力暴露给 QML。
// 业务代码，不含平台判断。
#pragma once

#include "cpap/input/action.h"

#include <QObject>
#include <QRectF>
#include <QString>
#include <QUrl>

#include "cpap/player/player_service.h"

namespace cpap {

class InputRouter;
class IVideoPresenter;

class AppController : public QObject {
    Q_OBJECT
    Q_PROPERTY(cpap::PlayerService* player READ player CONSTANT)
    Q_PROPERTY(QString screen READ screen NOTIFY screenChanged)
    Q_PROPERTY(bool fullscreen READ fullscreen NOTIFY fullscreenChanged)
    Q_PROPERTY(bool controlsVisible READ controlsVisible NOTIFY controlsVisibleChanged)
    Q_PROPERTY(bool focusVisible READ focusVisible NOTIFY focusVisibleChanged)
    Q_PROPERTY(bool contextMenuOpen READ contextMenuOpen NOTIFY contextMenuOpenChanged)
    Q_PROPERTY(bool hasTouch READ hasTouch NOTIFY deviceProfileChanged)
    Q_PROPERTY(bool hasPointer READ hasPointer NOTIFY deviceProfileChanged)
    Q_PROPERTY(bool hasGamepad READ hasGamepad NOTIFY deviceProfileChanged)
    Q_PROPERTY(QString gamepadKind READ gamepadKind NOTIFY deviceProfileChanged)
    Q_PROPERTY(QString toast READ toast NOTIFY toastChanged)
    Q_PROPERTY(bool reduceMotion READ reduceMotion CONSTANT)
    Q_PROPERTY(QString backendName READ backendName CONSTANT)
    Q_PROPERTY(bool videoAvailable READ videoAvailable CONSTANT)
    Q_PROPERTY(QObject* videoSource READ videoSource NOTIFY videoSourceChanged)

public:
    AppController(PlayerService* player, InputRouter* router, QObject* parent = nullptr);

    PlayerService* player() const { return player_; }
    QString screen() const { return screen_; }
    bool fullscreen() const { return fullscreen_; }
    bool controlsVisible() const { return controlsVisible_; }
    bool focusVisible() const { return focusVisible_; }
    bool contextMenuOpen() const { return contextMenuOpen_; }
    bool hasTouch() const;
    bool hasPointer() const;
    bool hasGamepad() const;
    QString gamepadKind() const;
    QString toast() const { return toast_; }
    bool reduceMotion() const;
    QString backendName() const;
    bool videoAvailable() const { return videoAvailable_; }
    QObject* videoSource() const { return videoSource_; }

    void setVideoPresenter(IVideoPresenter* presenter);
    void setVideoSource(QObject* source);

public slots:
    void openUrl(const QUrl& url);
    void requestScreen(const QString& name);
    void toggleFullscreen();
    void exitFullscreen();
    void back();
    void toggleControls();
    void showControls();
    void openContextMenu();
    void closeContextMenu();
    void showToast(const QString& text);
    void setVideoRect(qreal x, qreal y, qreal w, qreal h);
    void setTextInputActive(bool active);
    void setDialogOpen(bool open);
    void setControlsVisible(bool visible);
    void quit();
    void requestOpenFile();
    void requestOpenUrl();

    /// 由 QML 的视频槽位在尺寸变化时调用
    Q_INVOKABLE void updateVideoGeometry(qreal x, qreal y, qreal w, qreal h);

signals:
    void screenChanged();
    void fullscreenChanged();
    void controlsVisibleChanged();
    void focusVisibleChanged();
    void contextMenuOpenChanged();
    void deviceProfileChanged();
    void toastChanged();
    void confirmRequested();
    void focusMoveRequested(int direction);
    void openFileRequested();
    void openUrlRequested();
    void videoSourceChanged();
    void userActivity();

private:
    void handleAction(ActionId action);
    void setScreen(const QString& name);
    void setFullscreenInternal(bool value);
    void refreshProfile();

    PlayerService* player_ = nullptr;
    InputRouter* router_ = nullptr;
    IVideoPresenter* presenter_ = nullptr;
    QString screen_ = QStringLiteral("home");
    bool fullscreen_ = false;
    bool controlsVisible_ = true;
    bool focusVisible_ = false;
    bool contextMenuOpen_ = false;
    QString toast_;
    bool videoAvailable_ = false;
    QObject* videoSource_ = nullptr;
};

} // namespace cpap
