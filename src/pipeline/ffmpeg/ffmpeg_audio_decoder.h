// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 音频解码：FFmpeg → float32 交错（可直接写入 IAudioSink）。
// 与视频解码共用同一个解封装器，避免二次读盘。
#pragma once

#include <string>

#include "cpap/pipeline/video_frame.h"

struct AVCodecContext;
struct AVFrame;
struct AVStream;
struct SwrContext;

namespace cpap::pipeline {

class FfmpegDemuxer;

class FfmpegAudioDecoder {
public:
    FfmpegAudioDecoder();
    ~FfmpegAudioDecoder();

    FfmpegAudioDecoder(const FfmpegAudioDecoder&) = delete;
    FfmpegAudioDecoder& operator=(const FfmpegAudioDecoder&) = delete;

    /// 打开当前选中的音频流，并配置重采样到 outSampleRate / outChannels 的 float32。
    bool open(FfmpegDemuxer& demuxer, int outSampleRate, int outChannels, std::string* err);

    bool valid() const { return ctx_ != nullptr; }
    int streamIndex() const { return streamIndex_; }
    AudioFormat sourceFormat() const { return source_; }

    /// 送包（非本流的包会被忽略）。
    void sendPacket(const void* packet);

    /// 取一帧，写入交错 float 缓冲。返回 true 表示拿到数据（frames > 0）。
    bool receive(float* out, int outCapacityFrames, int* gotFrames);

    void flush();

private:
    void close();
    bool convert(AVFrame* frame, float* out, int outCapacityFrames, int* gotFrames);

    AVCodecContext* ctx_ = nullptr;
    AVFrame* decoded_ = nullptr;
    SwrContext* swr_ = nullptr;
    int streamIndex_ = -1;
    int outSampleRate_ = 48000;
    int outChannels_ = 2;
    AudioFormat source_;
};

} // namespace cpap::pipeline
