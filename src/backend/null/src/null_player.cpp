// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/backend/null/null_player.h"

#include <QFileInfo>
#include <QString>

#include <algorithm>

namespace cpap {

namespace {

std::string fileNameOf(std::string_view url) {
    const QString q = QString::fromUtf8(url.data(), static_cast<int>(url.size()));
    const QString name = QFileInfo(q).fileName();
    if (name.isEmpty()) return std::string(url);
    return name.toStdString();
}

} // namespace

NullPlayer::NullPlayer(QObject* parent) : QObject(parent) {
    timer_.setInterval(100);
    timer_.setTimerType(Qt::PreciseTimer);
    QObject::connect(&timer_, &QTimer::timeout, this, [this] { tick(); });

    status_.state = PlaybackState::Idle;
    status_.volume = 100.0f;
    status_.speed = 1.0;
    status_.seekable = true;
    status_.outputHdr = HdrKind::Sdr;
}

NullPlayer::~NullPlayer() = default;

void NullPlayer::setStatusSink(IStatusSink* sink) {
    sink_ = sink;
}

bool NullPlayer::open(std::string_view url, std::string* error) {
    if (url.empty()) {
        if (error) *error = "empty url";
        return false;
    }

    status_ = PlayerStatus{};
    status_.state = PlaybackState::Opening;
    status_.seekable = true;
    status_.volume = 100.0f;
    status_.speed = 1.0;
    status_.media.title = fileNameOf(url);
    status_.media.durationMs = 10 * 60 * 1000;
    status_.media.width = 1920;
    status_.media.height = 1080;
    status_.media.fps = 24.0;
    status_.media.hasVideo = true;
    status_.media.hasAudio = true;
    status_.media.audioChannels = 2;
    status_.media.audioSampleRate = 48000;
    status_.media.videoCodec = "null";
    status_.media.audioCodec = "null";
    status_.media.sourceHdr = HdrKind::Sdr;
    status_.durationMs = status_.media.durationMs;
    status_.audioTrackCount = 1;
    status_.audioTrackId = 0;
    status_.subtitleTrackCount = 0;
    status_.subtitleTrackId = -1;
    status_.subtitleVisible = false;
    status_.outputHdr = HdrKind::Sdr;

    opened_ = true;
    lastTickMs_ = 0;
    clock_.start();
    publish();

    // 模拟“打开中 → 播放中”
    QTimer::singleShot(150, this, [this] {
        if (!opened_) return;
        status_.state = PlaybackState::Playing;
        lastTickMs_ = clock_.elapsed();
        publish();
        timer_.start();
    });
    return true;
}

void NullPlayer::close() {
    timer_.stop();
    opened_ = false;
    status_ = PlayerStatus{};
    status_.volume = 100.0f;
    status_.speed = 1.0;
    publish();
}

void NullPlayer::setPaused(bool paused) {
    if (!opened_) return;
    if (paused && status_.state == PlaybackState::Playing) {
        status_.state = PlaybackState::Paused;
        publish();
    } else if (!paused && status_.state == PlaybackState::Paused) {
        status_.state = PlaybackState::Playing;
        lastTickMs_ = clock_.elapsed();
        publish();
    }
}

void NullPlayer::stop() {
    timer_.stop();
    opened_ = false;
    status_.state = PlaybackState::Idle;
    status_.positionMs = 0;
    publish();
}

void NullPlayer::seekTo(int64_t ms) {
    if (!opened_) return;
    status_.positionMs = clampPosition(ms, status_.durationMs);
    if (status_.state == PlaybackState::Ended) {
        status_.state = PlaybackState::Paused;
    }
    publish();
}

void NullPlayer::seekBy(int64_t deltaMs) {
    seekTo(status_.positionMs + deltaMs);
}

void NullPlayer::stepFrame(int direction) {
    if (!opened_) return;
    status_.positionMs = clampPosition(status_.positionMs + (direction >= 0 ? 40 : -40),
                                     status_.durationMs);
    if (status_.state == PlaybackState::Playing) {
        status_.state = PlaybackState::Paused;
    }
    publish();
}

void NullPlayer::setVolume(float volume) {
    status_.volume = clampVolume(volume);
    publish();
}

void NullPlayer::setMuted(bool muted) {
    status_.muted = muted;
    publish();
}

void NullPlayer::setSpeed(double speed) {
    status_.speed = clampSpeed(speed);
    publish();
}

void NullPlayer::selectAudioTrack(int) {
    // 单音轨演示后端：忽略
}

void NullPlayer::selectSubtitleTrack(int) {
    // 无字幕轨：忽略
}

void NullPlayer::setSubtitleVisible(bool visible) {
    status_.subtitleVisible = visible;
    publish();
}

void NullPlayer::setSubtitleFontSize(int) {
    // 演示后端无字幕渲染
}

void NullPlayer::setVideoOption(std::string_view, std::string_view) {
    // 演示后端无视频处理
}

PlayerStatus NullPlayer::status() const {
    return status_;
}

void NullPlayer::tick() {
    if (!opened_) return;
    if (status_.state != PlaybackState::Playing) {
        lastTickMs_ = clock_.elapsed();
        return;
    }

    const int64_t now = clock_.elapsed();
    const int64_t delta = now - lastTickMs_;
    lastTickMs_ = now;

    status_.positionMs += static_cast<int64_t>(static_cast<double>(delta) * status_.speed);
    if (status_.positionMs >= status_.durationMs) {
        status_.positionMs = status_.durationMs;
        status_.state = PlaybackState::Ended;
        timer_.stop();
    }
    publish();
}

void NullPlayer::publish() {
    status_.hwdecActive = false;
    if (sink_) sink_->onStatus(status_);
}

} // namespace cpap
