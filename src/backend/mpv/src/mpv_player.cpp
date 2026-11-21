// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/backend/mpv/mpv_player.h"

#include <mpv/client.h>

#include "cpap/core/log.h"

#include <QFileInfo>
#include <QMetaObject>
#include <QString>
#include <QThread>

#include <cstring>

namespace cpap {

namespace {

std::string freeString(char* s) {
    if (!s) return {};
    std::string out(s);
    mpv_free(s);
    return out;
}

std::string getString(mpv_handle* h, const char* name) {
    return freeString(mpv_get_property_string(h, name));
}

bool getFlag(mpv_handle* h, const char* name, bool* value) {
    int flag = 0;
    if (mpv_get_property(h, name, MPV_FORMAT_FLAG, &flag) < 0) return false;
    *value = flag != 0;
    return true;
}

bool getInt(mpv_handle* h, const char* name, int64_t* value) {
    return mpv_get_property(h, name, MPV_FORMAT_INT64, value) >= 0;
}

bool getDouble(mpv_handle* h, const char* name, double* value) {
    return mpv_get_property(h, name, MPV_FORMAT_DOUBLE, value) >= 0;
}

HdrKind detectHdr(mpv_handle* h) {
    const std::string gamma = getString(h, "video-params/gamma");
    const std::string primaries = getString(h, "video-params/primaries");
    const bool wide = primaries == "bt.2020" || primaries == "bt2020";
    if (gamma == "pq" || gamma == "st2084") {
        if (wide) return HdrKind::Hdr10;
    }
    if (gamma == "hlg") return HdrKind::Hdr10; // HLG 归入 HDR 路径（v0.1 仅用于标注）
    return HdrKind::Sdr;
}

int64_t parseTrackId(mpv_handle* h, const char* name) {
    const std::string s = getString(h, name);
    if (s.empty() || s == "no" || s == "auto") return -1;
    try {
        return std::stoll(s);
    } catch (...) {
        return -1;
    }
}

} // namespace

MpvPlayer::MpvPlayer(QObject* parent) : QObject(parent) {
    mpv_ = mpv_create();
    if (!mpv_) return;

    mpv_set_option_string(mpv_, "vo", "libmpv");
    mpv_set_option_string(mpv_, "hwdec", "auto-safe");
    mpv_set_option_string(mpv_, "gpu-api", "opengl");
    mpv_set_option_string(mpv_, "vd-lavc-dr", "yes");
    mpv_set_option_string(mpv_, "tone-mapping", "auto");
    mpv_set_option_string(mpv_, "hdr-compute-peak", "yes");
    mpv_set_option_string(mpv_, "keep-open", "yes");
    mpv_set_option_string(mpv_, "idle", "yes");
    mpv_set_option_string(mpv_, "terminal", "no");
    mpv_set_option_string(mpv_, "input-default-bindings", "no");
    mpv_set_option_string(mpv_, "input-vo-keyboard", "no");
    mpv_set_option_string(mpv_, "osc", "no");
    mpv_set_option_string(mpv_, "osd-level", "0");
    mpv_set_option_string(mpv_, "audio-client-name", "cpAnyPlayer");

    if (mpv_initialize(mpv_) < 0) {
        mpv_terminate_destroy(mpv_);
        mpv_ = nullptr;
        return;
    }

    mpv_set_wakeup_callback(mpv_, [](void* ctx) {
        auto* self = static_cast<MpvPlayer*>(ctx);
        QMetaObject::invokeMethod(self, [self] { self->processEvents(); }, Qt::QueuedConnection);
    }, this);

    mpv_request_log_messages(mpv_, "warn");

    status_.state = PlaybackState::Idle;
    status_.volume = 100.0f;
    status_.speed = 1.0;
    status_.outputHdr = HdrKind::Sdr;

    positionTimer_.setInterval(100);
    positionTimer_.setTimerType(Qt::CoarseTimer);
    QObject::connect(&positionTimer_, &QTimer::timeout, this, [this] { publish(); });
}

MpvPlayer::~MpvPlayer() {
    qInfo() << "[cpap] ~MpvPlayer begin";
    positionTimer_.stop();
    if (mpv_) {
        mpv_set_wakeup_callback(mpv_, nullptr, nullptr);
        mpv_terminate_destroy(mpv_);
        mpv_ = nullptr;
    }
    qInfo() << "[cpap] ~MpvPlayer end";
}

void MpvPlayer::setStatusSink(IStatusSink* sink) {
    sink_ = sink;
}

bool MpvPlayer::open(std::string_view url, std::string* error) {
    if (!mpv_) {
        if (error) *error = "libmpv 未初始化";
        return false;
    }
    if (url.empty()) {
        if (error) *error = "empty url";
        return false;
    }

    status_ = PlayerStatus{};
    status_.state = PlaybackState::Opening;
    status_.seekable = true;
    status_.volume = 100.0f;
    status_.speed = 1.0;
    publish();

    if (!renderReady_) {
        // 渲染上下文尚未创建（视频槽位未上屏）。先排队，避免 vo=libmpv 初始化失败。
        pendingOpen_ = true;
        pendingUrl_ = std::string(url);
        positionTimer_.start();
        return true;
    }

    return loadFile(url, error);
}

bool MpvPlayer::loadFile(std::string_view url, std::string* error) {
    const char* cmd[] = {"loadfile", nullptr, "replace", nullptr};
    const std::string file(url);
    cmd[1] = file.c_str();
    const int rc = mpv_command(mpv_, cmd);
    if (rc < 0) {
        if (error) *error = mpv_error_string(rc);
        status_.state = PlaybackState::Error;
        status_.error = ErrorCode::Internal;
        status_.errorDetail = error ? *error : "";
        publish();
        return false;
    }

    positionTimer_.start();
    return true;
}

void MpvPlayer::setRenderContextReady(bool ready) {
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(this, [this, ready] { setRenderContextReady(ready); },
                                  Qt::QueuedConnection);
        return;
    }

    renderReady_ = ready;
    if (ready && pendingOpen_) {
        pendingOpen_ = false;
        const std::string url = pendingUrl_;
        pendingUrl_.clear();
        std::string error;
        loadFile(url, &error);
    }
}

void MpvPlayer::close() {
    if (!mpv_) return;
    positionTimer_.stop();
    pendingOpen_ = false;
    pendingUrl_.clear();
    const char* cmd[] = {"stop", nullptr};
    mpv_command(mpv_, cmd);
    status_ = PlayerStatus{};
    status_.state = PlaybackState::Idle;
    status_.volume = 100.0f;
    status_.speed = 1.0;
    publish();
}

void MpvPlayer::setPaused(bool paused) {
    if (!mpv_) return;
    int flag = paused ? 1 : 0;
    mpv_set_property(mpv_, "pause", MPV_FORMAT_FLAG, &flag);
}

void MpvPlayer::stop() {
    if (!mpv_) return;
    positionTimer_.stop();
    const char* cmd[] = {"stop", nullptr};
    mpv_command(mpv_, cmd);
    status_.state = PlaybackState::Idle;
    status_.positionMs = 0;
    publish();
}

void MpvPlayer::seekTo(int64_t ms) {
    if (!mpv_) return;
    const double seconds = static_cast<double>(ms) / 1000.0;
    const std::string value = std::to_string(seconds);
    const char* cmd[] = {"seek", value.c_str(), "absolute", nullptr};
    mpv_command(mpv_, cmd);
}

void MpvPlayer::seekBy(int64_t deltaMs) {
    if (!mpv_) return;
    const double seconds = static_cast<double>(deltaMs) / 1000.0;
    const std::string value = std::to_string(seconds);
    const char* cmd[] = {"seek", value.c_str(), "relative", nullptr};
    mpv_command(mpv_, cmd);
}

void MpvPlayer::stepFrame(int direction) {
    if (!mpv_) return;
    const char* cmd[] = {direction >= 0 ? "frame-step" : "frame-back-step", nullptr};
    mpv_command(mpv_, cmd);
}

void MpvPlayer::setVolume(float volume) {
    if (!mpv_) return;
    double v = clampVolume(volume);
    mpv_set_property(mpv_, "volume", MPV_FORMAT_DOUBLE, &v);
}

void MpvPlayer::setMuted(bool muted) {
    if (!mpv_) return;
    int flag = muted ? 1 : 0;
    mpv_set_property(mpv_, "mute", MPV_FORMAT_FLAG, &flag);
}

void MpvPlayer::setSpeed(double speed) {
    if (!mpv_) return;
    double s = clampSpeed(speed);
    mpv_set_property(mpv_, "speed", MPV_FORMAT_DOUBLE, &s);
}

void MpvPlayer::selectAudioTrack(int id) {
    if (!mpv_) return;
    if (id == -2) {
        const char* cmd[] = {"cycle", "aid", nullptr};
        mpv_command(mpv_, cmd);
        return;
    }
    const std::string value = std::to_string(id);
    mpv_set_property_string(mpv_, "aid", value.c_str());
}

void MpvPlayer::selectSubtitleTrack(int id) {
    if (!mpv_) return;
    if (id == -2) {
        const char* cmd[] = {"cycle", "sid", nullptr};
        mpv_command(mpv_, cmd);
        return;
    }
    const std::string value = std::to_string(id);
    mpv_set_property_string(mpv_, "sid", value.c_str());
}

void MpvPlayer::setSubtitleVisible(bool visible) {
    if (!mpv_) return;
    int flag = visible ? 1 : 0;
    mpv_set_property(mpv_, "sub-visibility", MPV_FORMAT_FLAG, &flag);
}

void MpvPlayer::setSubtitleFontSize(int points) {
    if (!mpv_) return;
    int64_t size = points > 0 ? points : 55;
    mpv_set_property(mpv_, "sub-font-size", MPV_FORMAT_INT64, &size);
}

PlayerStatus MpvPlayer::status() const {
    return status_;
}

void MpvPlayer::processEvents() {
    if (!mpv_) return;
    while (true) {
        mpv_event* event = mpv_wait_event(mpv_, 0);
        if (!event || event->event_id == MPV_EVENT_NONE) break;

        switch (event->event_id) {
        case MPV_EVENT_START_FILE:
            status_.state = PlaybackState::Opening;
            break;
        case MPV_EVENT_FILE_LOADED:
            if (event->error < 0) {
                status_.state = PlaybackState::Error;
                status_.error = ErrorCode::UnsupportedFormat;
                status_.errorDetail = mpv_error_string(event->error);
            } else {
                status_.state = PlaybackState::Playing;
                status_.error = ErrorCode::None;
                status_.errorDetail.clear();
            }
            break;
        case MPV_EVENT_END_FILE: {
            const auto* end = static_cast<mpv_event_end_file*>(event->data);
            if (end && end->reason == MPV_END_FILE_REASON_EOF) {
                status_.state = PlaybackState::Ended;
            } else if (end && end->reason == MPV_END_FILE_REASON_ERROR) {
                status_.state = PlaybackState::Error;
                status_.error = ErrorCode::UnsupportedFormat;
                status_.errorDetail = mpv_error_string(end->error);
            }
            break;
        }
        case MPV_EVENT_PROPERTY_CHANGE:
            break;
        case MPV_EVENT_LOG_MESSAGE: {
            const auto* msg = static_cast<mpv_event_log_message*>(event->data);
            if (msg) {
                std::string line = "[mpv/";
                line += msg->level ? msg->level : "?";
                line += "] ";
                line += msg->text ? msg->text : "";
                cpap::logMessage(cpap::LogLevel::Debug, "mpv", line.c_str());
            }
            break;
        }
        default:
            break;
        }
    }
    publish();
}

void MpvPlayer::publish() {
    if (!mpv_) return;
    readProperties();
    if (sink_) sink_->onStatus(status_);
}

void MpvPlayer::readProperties() {
    bool flag = false;
    double number = 0.0;
    int64_t integer = 0;

    if (getDouble(mpv_, "time-pos", &number)) {
        status_.positionMs = static_cast<int64_t>(number * 1000.0);
    }
    if (getDouble(mpv_, "duration", &number) && number > 0.0) {
        status_.durationMs = static_cast<int64_t>(number * 1000.0);
        status_.media.durationMs = status_.durationMs;
    }
    if (getFlag(mpv_, "pause", &flag)) {
        if (flag) {
            if (status_.state == PlaybackState::Playing) status_.state = PlaybackState::Paused;
        } else {
            if (status_.state == PlaybackState::Paused) status_.state = PlaybackState::Playing;
        }
    }
    if (getFlag(mpv_, "eof-reached", &flag) && flag) {
        status_.state = PlaybackState::Ended;
    }
    if (getFlag(mpv_, "mute", &flag)) status_.muted = flag;
    if (getDouble(mpv_, "volume", &number)) status_.volume = static_cast<float>(number);
    if (getDouble(mpv_, "speed", &number)) status_.speed = number;

    if (getInt(mpv_, "width", &integer)) status_.media.width = static_cast<int>(integer);
    if (getInt(mpv_, "height", &integer)) status_.media.height = static_cast<int>(integer);
    if (getDouble(mpv_, "container-fps", &number)) status_.media.fps = number;

    const std::string title = getString(mpv_, "media-title");
    if (!title.empty()) status_.media.title = title;

    const std::string hwdec = getString(mpv_, "hwdec-current");
    status_.hwdecActive = !hwdec.empty() && hwdec != "no";

    status_.media.sourceHdr = detectHdr(mpv_);
    status_.outputHdr = HdrKind::Sdr; // v0.1：FBO 路径固定 SDR

    const std::string vcodec = getString(mpv_, "video-codec-name");
    if (!vcodec.empty()) status_.media.videoCodec = vcodec;
    const std::string acodec = getString(mpv_, "audio-codec-name");
    if (!acodec.empty()) status_.media.audioCodec = acodec;

    status_.media.hasVideo = status_.media.width > 0 && status_.media.height > 0;
    if (getInt(mpv_, "audio-params/channel-count", &integer)) {
        status_.media.audioChannels = static_cast<int>(integer);
    }
    if (getInt(mpv_, "audio-params/sample-rate", &integer)) {
        status_.media.audioSampleRate = static_cast<int>(integer);
    }
    status_.media.hasAudio = status_.media.audioChannels > 0;

    status_.audioTrackId = static_cast<int>(parseTrackId(mpv_, "aid"));
    status_.subtitleTrackId = static_cast<int>(parseTrackId(mpv_, "sid"));
    if (getFlag(mpv_, "sub-visibility", &flag)) status_.subtitleVisible = flag;

    int64_t count = 0;
    int audioCount = 0;
    int subCount = 0;
    if (getInt(mpv_, "track-list/count", &count)) {
        for (int64_t i = 0; i < count; ++i) {
            const std::string type = getString(mpv_, ("track-list/" + std::to_string(i) + "/type").c_str());
            if (type == "audio") ++audioCount;
            else if (type == "sub") ++subCount;
        }
    }
    status_.audioTrackCount = audioCount;
    status_.subtitleTrackCount = subCount;
    status_.seekable = status_.durationMs > 0;
}

} // namespace cpap
