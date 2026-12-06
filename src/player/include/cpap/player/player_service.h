// SPDX-License-Identifier: LGPL-2.1-or-later
// Qt 门面：把平台无关的 PlayerStatus / 命令映射成 Qt 属性与信号。
#pragma once

#include "cpap/core/player_backend.h"
#include "cpap/core/player_status.h"
#include "cpap/pipeline/video_caps.h"

#include <QImage>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantList>

#include <functional>
#include <memory>

namespace cpap {

class PlayerService : public QObject, public IStatusSink {
    Q_OBJECT
    Q_PROPERTY(int state READ state NOTIFY statusChanged)
    Q_PROPERTY(QString stateText READ stateText NOTIFY statusChanged)
    Q_PROPERTY(qint64 positionMs READ positionMs NOTIFY positionChanged)
    Q_PROPERTY(qint64 durationMs READ durationMs NOTIFY statusChanged)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY statusChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY statusChanged)
    Q_PROPERTY(double speed READ speed NOTIFY statusChanged)
    Q_PROPERTY(QString title READ title NOTIFY statusChanged)
    Q_PROPERTY(bool hasMedia READ hasMedia NOTIFY statusChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY statusChanged)
    Q_PROPERTY(bool seekable READ seekable NOTIFY statusChanged)
    Q_PROPERTY(bool subtitleVisible READ subtitleVisible NOTIFY statusChanged)
    Q_PROPERTY(bool hwdecActive READ hwdecActive NOTIFY statusChanged)
    Q_PROPERTY(QString outputHdr READ outputHdr NOTIFY statusChanged)
    Q_PROPERTY(QString sourceHdr READ sourceHdr NOTIFY statusChanged)
    Q_PROPERTY(QString videoInfo READ videoInfo NOTIFY statusChanged)
    /// 源视频尺寸（未知为 0）。窗口等比缩放与预览信息要用。
    Q_PROPERTY(int videoWidth READ videoWidth NOTIFY statusChanged)
    Q_PROPERTY(int videoHeight READ videoHeight NOTIFY statusChanged)
    /// 源视频帧率（未知为 0）。预览信息栏显示当前秒内帧位置/全局帧号要用。
    Q_PROPERTY(double videoFps READ videoFps NOTIFY statusChanged)
    Q_PROPERTY(QString audioInfo READ audioInfo NOTIFY statusChanged)
    Q_PROPERTY(QVariantList chapters READ chapters NOTIFY chaptersChanged)
    Q_PROPERTY(bool previewSupported READ previewSupported NOTIFY previewSupportedChanged)
    Q_PROPERTY(int previewRevision READ previewRevision NOTIFY previewFrameChanged)
    Q_PROPERTY(qint64 previewFrameMs READ previewFrameMs NOTIFY previewFrameChanged)
    // 管线能力（doc/17 §5）：UI 只读，用来选择浮层载体 / 展示信息，不分叉布局
    Q_PROPERTY(bool videoSceneTexture READ videoSceneTexture NOTIFY videoCapsChanged)
    Q_PROPERTY(bool videoHdrPassthrough READ videoHdrPassthrough NOTIFY videoCapsChanged)
    Q_PROPERTY(QString videoPipelineDetail READ videoPipelineDetail NOTIFY videoCapsChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY statusChanged)
    Q_PROPERTY(QString backendName READ backendName CONSTANT)

public:
    explicit PlayerService(QObject* parent = nullptr);
    ~PlayerService() override;

    /// 接管后端所有权。必须在 QML 加载前调用。
    void setBackend(std::unique_ptr<IPlayerBackend> backend, QString backendName);

    void onStatus(const PlayerStatus& status) override;

    const PlayerStatus& status() const { return status_; }

    int state() const { return static_cast<int>(status_.state); }
    QString stateText() const;
    qint64 positionMs() const { return status_.positionMs; }
    qint64 durationMs() const { return status_.durationMs; }
    double volume() const { return status_.volume; }
    bool muted() const { return status_.muted; }
    double speed() const { return status_.speed; }
    QString title() const;
    bool hasMedia() const { return hasMedia_; }
    bool playing() const { return status_.state == PlaybackState::Playing; }
    bool seekable() const { return status_.seekable; }
    bool subtitleVisible() const { return status_.subtitleVisible; }
    bool hwdecActive() const { return status_.hwdecActive; }
    QString outputHdr() const;
    QString sourceHdr() const;
    QString videoInfo() const;
    int videoWidth() const { return status_.media.width; }
    int videoHeight() const { return status_.media.height; }
    double videoFps() const { return status_.media.fps; }
    QString audioInfo() const;
    QVariantList chapters() const;
    QString errorText() const;
    QString backendName() const { return backendName_; }

    /// 由 app 注入的缩略图后端（第二路解码），保持 player 层与具体后端解耦。
    void setPreviewBackend(bool available,
                           std::function<void(const QString&)> openFile,
                           std::function<void(qint64, bool, int)> requestFrame);
    /// 只切换「预览当前是否可用」，不动已注入的后端回调。
    /// 缩略图在某个文件上打不开时置 false，换片成功后能再置回 true。
    void setPreviewAvailable(bool available);
    /// 后端交回一帧缩略图；positionMs 是该帧在片中的**真实**时间戳
    /// （关键帧 seek 会落在关键帧上，与光标请求位置可能不同）。
    void deliverPreviewFrame(const QImage& image, qint64 positionMs = -1);

public slots:
    void open(const QUrl& url);
    void close();
    void togglePause();
    void setPaused(bool paused);
    void stop();
    void seekBy(qint64 deltaMs);
    void seekTo(qint64 ms);
    void stepFrame(int direction);
    void setVolume(double volume);
    void setMuted(bool muted);
    void setSpeed(double speed);
    /// 原生视频平面尺寸（像素），无原生平面的后端忽略。
    void setSurfaceSize(int width, int height);
    void cycleAudioTrack();
    void cycleSubtitleTrack();
    void toggleSubtitle();
    void setSubtitleVisible(bool visible);
    void setSubtitleFontSize(int points);
    void setSubtitleOption(const QString& name, const QString& value);
    void setVideoOption(const QString& name, const QString& value);

    /// 抓取某一时刻的缩略图（悬停/拖动进度条时用）；maxHeight 为像素高度，
    /// exact=false 表示只要关键帧（拖动中追求响应速度）。
    Q_INVOKABLE void requestPreviewAt(int positionMs, int maxHeight = 72, bool exact = true);

    QImage previewFrame() const { return previewFrame_; }
    int previewRevision() const { return previewRevision_; }
    qint64 previewFrameMs() const { return previewFrameMs_; }
    bool previewSupported() const { return previewSupported_; }

    /// 后端能力声明（由 app 层注入）。
    void setVideoCaps(const pipeline::VideoCaps& caps);
    const pipeline::VideoCaps& videoCaps() const { return videoCaps_; }
    bool videoSceneTexture() const { return videoCaps_.sceneTexture; }
    bool videoHdrPassthrough() const { return videoCaps_.hdrPassthrough; }
    QString videoPipelineDetail() const { return videoCaps_.detail; }

signals:
    void statusChanged();
    void positionChanged();
    void chaptersChanged();
    void previewFrameChanged();
    void previewSupportedChanged();
    void videoCapsChanged();
    void errorOccurred(int code, const QString& message);
    void mediaOpened(const QString& title);

private:
    void emitFromStatus(const PlayerStatus& next, bool force);
    void pushStatus(const PlayerStatus& next);

    std::unique_ptr<IPlayerBackend> backend_;
    PlayerStatus status_{};
    bool hasMedia_ = false;
    qint64 lastEmittedPosition_ = -1;
    QString backendName_ = QStringLiteral("none");
    QImage previewFrame_;
    int previewRevision_ = 0;
    qint64 previewFrameMs_ = -1;
    pipeline::VideoCaps videoCaps_;
    bool previewSupported_ = true;
    int previewFailures_ = 0;
    int pendingPreviewHeight_ = 72;
    std::function<void(const QString&)> previewOpen_;
    std::function<void(qint64, bool, int)> previewRequest_;
    QString previewPath_;
};

} // namespace cpap
