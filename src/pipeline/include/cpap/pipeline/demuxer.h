// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 管线契约 · 解封装
//
// 与 decoder.h 一样，这里只描述「形状」，不出现 FFmpeg 类型：
// Packet::data 是不透明句柄，由同一个实现（FFmpegDemuxer → FFmpegDecoder）解释。
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "cpap/pipeline/subtitle.h"
#include "cpap/pipeline/video_frame.h"

namespace cpap::pipeline {

/// 一个解封装后的包。
struct Packet {
    int streamIndex = -1;
    int64_t ptsMs = 0;
    int64_t dtsMs = 0;
    int64_t durationMs = 0;
    bool keyframe = false;

    /// 底层包（FFmpeg 实现里是 AVPacket*，带引用计数）。
    std::shared_ptr<void> data;
};

struct VideoStreamInfo {
    int index = -1;
    std::string codec;        ///< "hevc" / "h264" / "av1" ...
    std::string pixelFormat;  ///< 码流像素格式名，仅用于日志
    int width = 0;
    int height = 0;
    double frameRate = 0.0;
    int bitDepth = 8;
    bool interlaced = false;
    ColorInfo color;
};

struct AudioStreamInfo {
    int index = -1;
    std::string codec;
    int sampleRate = 0;
    int channels = 0;
    int bitDepth = 0;
};

/// 内嵌附件（mkv 里最常见的是字体文件）。发行/播放都不落盘，直接交给 libass。
struct MediaAttachment {
    std::string name;
    std::string mimeType;
    std::vector<uint8_t> data;
};

/// 媒体静态信息（open 之后有效）。UI 的「媒体信息」面板直接读它。
struct MediaInfo {
    std::string url;
    std::string container;
    int64_t durationMs = 0;
    int64_t startTimeMs = 0;
    int64_t bitrate = 0;

    std::vector<VideoStreamInfo> video;
    std::vector<AudioStreamInfo> audio;
    std::vector<SubtitleStreamInfo> subtitle;

    int defaultVideo = -1;  ///< 默认视频流的下标（video[] 内），-1 = 无
    int defaultAudio = -1;
    int defaultSubtitle = -1;

    bool hasVideo() const { return defaultVideo >= 0; }
    bool hasAudio() const { return defaultAudio >= 0; }
    bool hasSubtitles() const { return !subtitle.empty(); }

    const VideoStreamInfo* videoStream() const
    {
        return defaultVideo >= 0 && defaultVideo < int(video.size())
                   ? &video[size_t(defaultVideo)]
                   : nullptr;
    }

    const AudioStreamInfo* audioStream() const
    {
        return defaultAudio >= 0 && defaultAudio < int(audio.size())
                   ? &audio[size_t(defaultAudio)]
                   : nullptr;
    }
};

class IDemuxer {
public:
    virtual ~IDemuxer() = default;

    virtual bool open(const std::string& url, std::string* err) = 0;
    virtual const MediaInfo& info() const = 0;

    /// 读下一个包。返回 false 表示没包可读，用 eof() 区分「结束」与「出错」。
    virtual bool readPacket(Packet* out) = 0;
    virtual bool eof() const = 0;

    /// 跳到 ptsMs（毫秒，相对文件起点）。成功后解码器需要 flush()。
    virtual bool seek(int64_t ptsMs) = 0;

    /// 选择要输出包的流（-1 = 不输出该类型）。
    virtual void selectStreams(int videoIndex, int audioIndex, int subtitleIndex = -1) = 0;

    /// 只切换字幕流（AVStream index，运行期换轨用；-1 = 关）。
    virtual void selectSubtitleStream(int streamIndex) = 0;

    /// 读取内嵌附件（字体）。opend 之后、开始播放之前调用一次。
    virtual bool readAttachments(std::vector<MediaAttachment>* out) = 0;

    virtual const std::string& lastError() const = 0;
    virtual void close() = 0;
};

} // namespace cpap::pipeline
