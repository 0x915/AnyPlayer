// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 平台音频输出 · Windows WASAPI
//
// 规格目标（doc/17 §7）：float32、多声道、高采样率、独占模式。
//   · 独占模式（exclusive）：直接按源格式输出，最高保真；设备不支持时自动回落
//   · 共享模式（shared）：使用设备混音格式（系统重采样），保证一定能出声
// 相关平台 API 只出现在本文件（C4）。
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "cpap/pipeline/audio_sink.h"

namespace cpap::pipeline {

class WasapiSink final : public IAudioSink {
public:
    WasapiSink();
    ~WasapiSink() override;

    WasapiSink(const WasapiSink&) = delete;
    WasapiSink& operator=(const WasapiSink&) = delete;

    bool open(const AudioFormat& format, std::string* err) override;
    void close() override;

    AudioFormat actualFormat() const override { return actual_; }
    long long write(const void* data, long long bytes) override;
    void flush() override;
    void setPaused(bool paused) override;
    void setVolume(double volume) override;
    void setMuted(bool muted) override;

    long long playedSamples() const override;
    double bufferedSeconds() const override;
    const char* platformTag() const override { return "wasapi"; }

    /// 是否成功进入独占模式（UI 可据此显示"独占"）。
    bool exclusiveMode() const { return exclusive_; }

private:
    struct Impl;
    Impl* impl_ = nullptr;

    AudioFormat actual_;
    bool exclusive_ = false;

    // 播放线程
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> paused_{false};
    std::atomic<double> volume_{1.0};
    std::atomic<bool> muted_{false};

    // 环形缓冲（按字节）
    std::vector<uint8_t> ring_;
    size_t readPos_ = 0;
    size_t writePos_ = 0;
    size_t used_ = 0;
    mutable std::mutex ringMutex_;
    std::condition_variable ringCv_;

    int bytesPerFrame_ = 0;
    int sampleRate_ = 48000;

    std::atomic<long long> framesRendered_{0};

    void renderLoop();
};

} // namespace cpap::pipeline
