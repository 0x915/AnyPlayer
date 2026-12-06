// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/player/player_service.h"

#include <QDebug>
#include <QFileInfo>
#include <QUrl>

#include <cmath>
#include <utility>

namespace cpap {

namespace {

QString toQString(const std::string& s) {
    return QString::fromUtf8(s.data(), static_cast<int>(s.size()));
}

QString formatInfo(int w, int h, double fps) {
    if (w <= 0 || h <= 0) return {};
    QString text = QStringLiteral("%1×%2").arg(w).arg(h);
    if (fps > 0.01) text += QStringLiteral(" · %1 fps").arg(QString::number(fps, 'f', 3));
    return text;
}

} // namespace

PlayerService::PlayerService(QObject* parent) : QObject(parent) {}

PlayerService::~PlayerService() = default;

void PlayerService::setVideoCaps(const pipeline::VideoCaps& caps) {
    const bool changed = caps.sink != videoCaps_.sink
                         || caps.decoder != videoCaps_.decoder
                         || caps.renderer != videoCaps_.renderer
                         || caps.sceneTexture != videoCaps_.sceneTexture
                         || caps.hdrPassthrough != videoCaps_.hdrPassthrough
                         || caps.detail != videoCaps_.detail;
    videoCaps_ = caps;
    if (changed) emit videoCapsChanged();
}

void PlayerService::setBackend(std::unique_ptr<IPlayerBackend> backend, QString backendName) {
    backend_ = std::move(backend);
    backendName_ = std::move(backendName);
    if (backend_) {
        backend_->setStatusSink(this);
        status_ = backend_->status();
    }
}

void PlayerService::onStatus(const PlayerStatus& status) {
    pushStatus(status);
}

void PlayerService::pushStatus(const PlayerStatus& next) {
    const bool stateDidChange = next.state != status_.state;
    const bool positionDidChange = next.positionMs != status_.positionMs;
    const bool chaptersDidChange = next.chapters != status_.chapters;
    const bool otherDidChange = next.durationMs != status_.durationMs
        || next.volume != status_.volume
        || next.muted != status_.muted
        || next.speed != status_.speed
        || next.seekable != status_.seekable
        || next.buffering != status_.buffering
        || next.hwdecActive != status_.hwdecActive
        || next.outputHdr != status_.outputHdr
        || next.audioTrackId != status_.audioTrackId
        || next.subtitleTrackId != status_.subtitleTrackId
        || next.subtitleVisible != status_.subtitleVisible
        || next.media.title != status_.media.title
        || next.media.durationMs != status_.media.durationMs
        || next.error != status_.error;

    const PlayerStatus previous = status_;
    status_ = next;
    status_.revision = previous.revision + 1;

    if (previous.state != next.state) {
        qInfo() << "[cpap] state" << toString(next.state) << "pos" << next.positionMs
                << (next.errorDetail.empty() ? "" : next.errorDetail.c_str());
    }

    if (stateDidChange && (next.state == PlaybackState::Opening
                          || next.state == PlaybackState::Playing
                          || next.state == PlaybackState::Ended)) {
        hasMedia_ = next.state != PlaybackState::Idle;
    }
    if (next.state == PlaybackState::Idle) {
        hasMedia_ = false;
    }

    emitFromStatus(next, stateDidChange || otherDidChange);
    if (chaptersDidChange) emit chaptersChanged();

    if (positionDidChange && !(stateDidChange || otherDidChange)) {
        // 位置更新节流：>= 100ms 才发
        if (lastEmittedPosition_ < 0 || std::llabs(next.positionMs - lastEmittedPosition_) >= 100
            || next.positionMs == next.durationMs) {
            lastEmittedPosition_ = next.positionMs;
            emit positionChanged();
        }
    } else if (stateDidChange || otherDidChange) {
        lastEmittedPosition_ = next.positionMs;
        emit positionChanged();
    }

    if (next.error != ErrorCode::None && next.error != previous.error) {
        emit errorOccurred(static_cast<int>(next.error), errorText());
    }
}

void PlayerService::emitFromStatus(const PlayerStatus&, bool force) {
    if (force) emit statusChanged();
}

void PlayerService::open(const QUrl& url) {
    if (!backend_) return;

    // 新文件：重新尝试缩略图能力，并清掉上一部的缩略图（否则会短暂显示旧片的帧）
    previewFailures_ = 0;
    previewFrameMs_ = -1;
    previewFrame_ = QImage();
    ++previewRevision_;
    emit previewFrameChanged();
    previewPath_ = url.isLocalFile() ? url.toLocalFile() : QString();
    if (previewOpen_ && !previewPath_.isEmpty())
        previewOpen_(previewPath_);

    QString local = url.isLocalFile() ? url.toLocalFile() : url.toString();
    if (local.trimmed().isEmpty()) return;

    std::string error;
    const bool ok = backend_->open(local.toStdString(), &error);
    if (!ok) {
        qInfo() << "[cpap] backend open failed:" << QString::fromStdString(error);
        PlayerStatus failed = backend_->status();
        failed.state = PlaybackState::Error;
        failed.error = ErrorCode::FileNotFound;
        failed.errorDetail = error;
        pushStatus(failed);
        return;
    }
    const QString name = url.isLocalFile() ? QFileInfo(local).fileName() : local;
    emit mediaOpened(name);
}

void PlayerService::close() {
    previewFrameMs_ = -1;
    if (backend_) backend_->close();
}

void PlayerService::togglePause() {
    if (!backend_) return;
    if (status_.state == PlaybackState::Ended) {
        backend_->seekTo(0);
        backend_->setPaused(false);
        return;
    }
    const bool paused = status_.state == PlaybackState::Paused;
    backend_->setPaused(!paused);
}

void PlayerService::setPaused(bool paused) {
    if (!backend_) return;
    if (status_.state == PlaybackState::Ended && !paused) {
        backend_->seekTo(0);
    }
    backend_->setPaused(paused);
}

void PlayerService::stop() {
    if (backend_) backend_->stop();
}

void PlayerService::seekBy(qint64 deltaMs) {
    if (!backend_) return;
    int64_t target = clampPosition(status_.positionMs + deltaMs, status_.durationMs);
    backend_->seekTo(target);
}

void PlayerService::seekTo(qint64 ms) {
    if (!backend_) return;
    backend_->seekTo(clampPosition(ms, status_.durationMs));
}

void PlayerService::stepFrame(int direction) {
    if (backend_) backend_->stepFrame(direction);
}

void PlayerService::setVolume(double volume) {
    if (!backend_) return;
    backend_->setVolume(clampVolume(static_cast<float>(volume)));
}

void PlayerService::setMuted(bool muted) {
    if (backend_) backend_->setMuted(muted);
}

void PlayerService::setSpeed(double speed) {
    if (backend_) backend_->setSpeed(clampSpeed(speed));
}

void PlayerService::setSurfaceSize(int width, int height) {
    if (backend_) backend_->setSurfaceSize(width, height);
}

void PlayerService::cycleAudioTrack() {
    if (backend_) backend_->selectAudioTrack(-2); // -2: 下一轨（后端约定）
}

void PlayerService::cycleSubtitleTrack() {
    if (backend_) backend_->selectSubtitleTrack(-2);
}

void PlayerService::toggleSubtitle() {
    if (backend_) backend_->setSubtitleVisible(!status_.subtitleVisible);
}

void PlayerService::setSubtitleVisible(bool visible) {
    if (backend_) backend_->setSubtitleVisible(visible);
}

void PlayerService::setSubtitleFontSize(int points) {
    if (backend_) backend_->setSubtitleFontSize(points);
}

void PlayerService::setSubtitleOption(const QString& name, const QString& value) {
    if (!backend_) return;
    const QByteArray n = name.toUtf8();
    const QByteArray v = value.toUtf8();
    backend_->setSubtitleOption(std::string_view(n.constData(), static_cast<size_t>(n.size())),
                               std::string_view(v.constData(), static_cast<size_t>(v.size())));
}

void PlayerService::setVideoOption(const QString& name, const QString& value) {
    if (!backend_) return;
    const QByteArray n = name.toUtf8();
    const QByteArray v = value.toUtf8();
    backend_->setVideoOption(std::string_view(n.constData(), static_cast<size_t>(n.size())),
                             std::string_view(v.constData(), static_cast<size_t>(v.size())));
}

void PlayerService::setPreviewBackend(bool available,
                                      std::function<void(const QString&)> openFile,
                                      std::function<void(qint64, bool, int)> requestFrame) {
    previewOpen_ = std::move(openFile);
    previewRequest_ = std::move(requestFrame);

    const bool supported = available && static_cast<bool>(previewRequest_);
    if (previewSupported_ != supported) {
        previewSupported_ = supported;
        emit previewSupportedChanged();
    }
    if (supported && !previewPath_.isEmpty())
        previewOpen_(previewPath_);
}

void PlayerService::setPreviewAvailable(bool available) {
    if (previewSupported_ == available) return;
    previewSupported_ = available;
    emit previewSupportedChanged();
}

void PlayerService::deliverPreviewFrame(const QImage& image, qint64 positionMs) {
    if (image.isNull()) return;

    QImage scaled = image;
    if (pendingPreviewHeight_ > 0 && scaled.height() > pendingPreviewHeight_) {
        scaled = scaled.scaledToHeight(pendingPreviewHeight_, Qt::SmoothTransformation);
    }

    previewFrame_ = scaled;
    previewFrameMs_ = positionMs;
    ++previewRevision_;
    emit previewFrameChanged();
}

void PlayerService::requestPreviewAt(int positionMs, int maxHeight, bool exact) {
    pendingPreviewHeight_ = maxHeight > 0 ? maxHeight : 72;

    // 优先用第二路解码取「指定时刻」的帧（悬停与拖动都可用）
    if (previewSupported_ && previewRequest_) {
        previewRequest_(positionMs, exact, pendingPreviewHeight_);
        return;
    }

    // 回退：主实例当前帧（仅在暂停时有意义，例如拖动时）
    if (!backend_) return;

    const FrameImage frame = backend_->grabFrame();
    if (!frame.valid()) return;

    // BGRA/BGRX → QImage::Format_RGB32（小端下字节序一致）
    QImage image(frame.data.data(), frame.width, frame.height, frame.stride,
                 QImage::Format_RGB32);
    if (image.isNull()) return;
    deliverPreviewFrame(image.copy(), positionMs);
}

QString PlayerService::stateText() const {
    switch (status_.state) {
    case PlaybackState::Idle:      return tr("就绪");
    case PlaybackState::Opening:   return tr("打开中");
    case PlaybackState::Buffering: return tr("缓冲中");
    case PlaybackState::Playing:   return tr("播放中");
    case PlaybackState::Paused:    return tr("已暂停");
    case PlaybackState::Ended:     return tr("已结束");
    case PlaybackState::Error:     return tr("错误");
    }
    return {};
}

QString PlayerService::title() const {
    return toQString(status_.media.title);
}

QString PlayerService::outputHdr() const {
    return QString::fromLatin1(toString(status_.outputHdr));
}

QString PlayerService::sourceHdr() const {
    return QString::fromLatin1(toString(status_.media.sourceHdr));
}

QString PlayerService::videoInfo() const {
    return formatInfo(status_.media.width, status_.media.height, status_.media.fps);
}

QVariantList PlayerService::chapters() const {
    QVariantList list;
    list.reserve(static_cast<qsizetype>(status_.chapters.size()));
    for (const auto& chapter : status_.chapters) {
        QVariantMap item;
        item.insert(QStringLiteral("title"), toQString(chapter.title));
        item.insert(QStringLiteral("timeMs"), chapter.timeMs);
        list.append(item);
    }
    return list;
}

QString PlayerService::audioInfo() const {
    if (status_.media.audioChannels <= 0) return {};
    return QStringLiteral("%1 ch · %2 Hz")
        .arg(status_.media.audioChannels)
        .arg(status_.media.audioSampleRate);
}

QString PlayerService::errorText() const {
    switch (status_.error) {
    case ErrorCode::None:               return {};
    case ErrorCode::FileNotFound:       return tr("文件不存在或无法访问");
    case ErrorCode::UnsupportedFormat:  return tr("不支持该格式");
    case ErrorCode::DecoderUnavailable: return tr("无法解码该视频");
    case ErrorCode::AudioUnavailable:   return tr("音频设备不可用");
    case ErrorCode::Network:            return tr("网络错误");
    case ErrorCode::Internal:           return tr("播放失败");
    }
    return {};
}

} // namespace cpap
