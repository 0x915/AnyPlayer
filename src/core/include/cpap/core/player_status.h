// SPDX-License-Identifier: LGPL-2.1-or-later
// cpAnyPlayer — 核心状态契约（不依赖 Qt）
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cpap {

struct Chapter {
    std::string title;
    int64_t timeMs = 0;

    bool operator==(const Chapter&) const = default;
};

enum class PlaybackState {
    Idle,
    Opening,
    Buffering,
    Playing,
    Paused,
    Ended,
    Error,
};

enum class HdrKind {
    Unknown,
    Sdr,
    Hdr10,
    Hdr10Plus,
    DolbyVision,
};

enum class ErrorCode {
    None,
    FileNotFound,
    UnsupportedFormat,
    DecoderUnavailable,
    AudioUnavailable,
    Network,
    Internal,
};

struct MediaInfo {
    std::string title;
    int64_t durationMs = 0;
    int width = 0;
    int height = 0;
    double fps = 0.0;
    HdrKind sourceHdr = HdrKind::Unknown;
    std::string videoCodec;
    std::string audioCodec;
    int audioChannels = 0;
    int audioSampleRate = 0;
    bool hasVideo = false;
    bool hasAudio = false;

    bool operator==(const MediaInfo&) const = default;
};
struct PlayerStatus {
    PlaybackState state = PlaybackState::Idle;
    int64_t positionMs = 0;
    int64_t durationMs = 0;
    float volume = 100.0f;
    bool muted = false;
    double speed = 1.0;
    bool seekable = false;
    bool buffering = false;
    bool hwdecActive = false;
    HdrKind outputHdr = HdrKind::Sdr;
    MediaInfo media{};

    int audioTrackId = -1;
    int subtitleTrackId = -1;
    bool subtitleVisible = false;
    int audioTrackCount = 0;
    int subtitleTrackCount = 0;
    std::vector<Chapter> chapters;

    ErrorCode error = ErrorCode::None;
    std::string errorDetail;
    uint64_t revision = 0;

    bool operator==(const PlayerStatus&) const = default;
};

// ---- 钳制与工具 ----

inline int64_t clampPosition(int64_t pos, int64_t duration) {
    if (pos < 0) return 0;
    if (duration > 0 && pos > duration) return duration;
    return pos;
}

inline float clampVolume(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 100.0f) return 100.0f;
    return v;
}

inline double clampSpeed(double s) {
    if (s < 0.25) return 0.25;
    if (s > 4.0) return 4.0;
    return s;
}

inline const char* toString(PlaybackState s) {
    switch (s) {
    case PlaybackState::Idle:      return "Idle";
    case PlaybackState::Opening:   return "Opening";
    case PlaybackState::Buffering: return "Buffering";
    case PlaybackState::Playing:   return "Playing";
    case PlaybackState::Paused:    return "Paused";
    case PlaybackState::Ended:     return "Ended";
    case PlaybackState::Error:     return "Error";
    }
    return "Unknown";
}

inline const char* toString(ErrorCode e) {
    switch (e) {
    case ErrorCode::None:               return "None";
    case ErrorCode::FileNotFound:       return "FileNotFound";
    case ErrorCode::UnsupportedFormat:  return "UnsupportedFormat";
    case ErrorCode::DecoderUnavailable: return "DecoderUnavailable";
    case ErrorCode::AudioUnavailable:   return "AudioUnavailable";
    case ErrorCode::Network:            return "Network";
    case ErrorCode::Internal:           return "Internal";
    }
    return "Unknown";
}

inline const char* toString(HdrKind h) {
    switch (h) {
    case HdrKind::Unknown:     return "unknown";
    case HdrKind::Sdr:         return "sdr";
    case HdrKind::Hdr10:       return "hdr10";
    case HdrKind::Hdr10Plus:   return "hdr10+";
    case HdrKind::DolbyVision: return "dolby-vision";
    }
    return "unknown";
}

} // namespace cpap
