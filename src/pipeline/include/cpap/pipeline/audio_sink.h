// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 管线契约 · 音频输出
//
// 目标（对齐 mpv 的 ao 层）：
//   · 高规格：float32、多声道、192kHz、独占模式
//   · 直通：AC3 / E-AC3 / TrueHD / DTS / DTS-HD（按设备能力协商）
//   · 平台实现隔离在 src/pipeline/platform/<platform>/：
//       Windows → WASAPI（shared / exclusive，含 bitstream）
//       Android → AAudio / Oboe（低延迟，含 HDR 无关的音频焦点处理）
//       Linux   → PipeWire（回退 PulseAudio / ALSA）
//   · 时钟：由本层提供单调的「已播放样本数」，音画同步以它为准
#pragma once

#include <functional>
#include <string>

#include "cpap/pipeline/video_frame.h"

namespace cpap::pipeline {

class IAudioSink {
public:
    virtual ~IAudioSink() = default;

    /// 打开设备。format 为期望值，实现可协商后通过 actualFormat() 返回。
    virtual bool open(const AudioFormat& format, std::string* err) = 0;
    virtual void close() = 0;

    /// 实际生效格式（可能与请求不同：采样率/声道/是否直通）。
    virtual AudioFormat actualFormat() const = 0;

    /// 写入 PCM（非直通）或位流（直通）。返回写入字节数，<0 表示错误。
    virtual long long write(const void* data, long long bytes) = 0;

    /// 清空缓冲（seek 时）。
    virtual void flush() = 0;

    /// 暂停/继续（不影响已排队数据）。
    virtual void setPaused(bool paused) = 0;

    /// 音量（0..100）与静音。直通时可能无效，实现应如实返回。
    virtual void setVolume(double volume) = 0;
    virtual void setMuted(bool muted) = 0;

    /// 已播放的样本数（时钟源，单调递增；seek 后由上层记录基准）。
    virtual long long playedSamples() const = 0;

    /// 缓冲占用（秒），用于欠载/过载判断。
    virtual double bufferedSeconds() const = 0;

    /// 设备断开/切换（蓝牙、HDMI 拔插）。
    std::function<void()> deviceLost;

    /// 平台标签，仅用于日志与「媒体信息」。
    virtual const char* platformTag() const = 0;
};

} // namespace cpap::pipeline
