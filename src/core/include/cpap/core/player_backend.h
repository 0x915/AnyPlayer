// SPDX-License-Identifier: LGPL-2.1-or-later
// 播放后端契约：交互面与效果面的唯一下行接口（不依赖 Qt）
#pragma once

#include "cpap/core/player_status.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cpap {

/// 单帧画面（BGRA/BGRX 布局），用于进度条缩略图预览。
struct FrameImage {
    int width = 0;
    int height = 0;
    int stride = 0;             // 字节/行
    std::vector<uint8_t> data;

    bool valid() const { return width > 0 && height > 0 && !data.empty(); }
};

class IStatusSink {
public:
    virtual ~IStatusSink() = default;

    /// 在 backend 的属主线程（UI 线程）回调。
    /// 实现方不得在此回调中再次调用 backend 的修改方法。
    virtual void onStatus(const PlayerStatus& status) = 0;
};

class IPlayerBackend {
public:
    virtual ~IPlayerBackend() = default;

    virtual void setStatusSink(IStatusSink* sink) = 0;

    /// 原生视频平面尺寸变化（像素）；无原生平面的后端忽略。
    virtual void setSurfaceSize(int width, int height) { (void)width; (void)height; }

    // ---- 生命周期 ----
    /// 打开媒体。成功返回 true；失败返回 false 并写入 error（UTF-8）。
    virtual bool open(std::string_view url, std::string* error) = 0;
    virtual void close() = 0;

    // ---- 传输控制 ----
    virtual void setPaused(bool paused) = 0;
    virtual void stop() = 0;
    virtual void seekTo(int64_t ms) = 0;
    virtual void seekBy(int64_t deltaMs) = 0;
    virtual void stepFrame(int direction) = 0;

    // ---- 音频 ----
    virtual void setVolume(float volume) = 0;   // 0..100
    virtual void setMuted(bool muted) = 0;
    virtual void setSpeed(double speed) = 0;    // 0.25..4.0

    // ---- 轨道 ----
    virtual void selectAudioTrack(int id) = 0;
    virtual void selectSubtitleTrack(int id) = 0;
    virtual void setSubtitleVisible(bool visible) = 0;
    virtual void setSubtitleFontSize(int points) = 0;

    /// 字幕外观选项（只影响明文轨道；ASS/SSA 轨道按脚本自身样式渲染）。
    /// 约定名（与 mpv 的 sub-* 语义一致）：
    ///   font-family / font-size / primary-color(#RRGGBB) / outline-color
    ///   / outline-width / shadow / bold(0|1) / italic(0|1)
    ///   / alignment(1..9 小键盘) / margin-v
    virtual void setSubtitleOption(std::string_view name, std::string_view value)
    {
        (void)name;
        (void)value;
    }

    /// 通用视频选项（mpv 属性名，如 scale / dscale / sharpen / gamma）。
    virtual void setVideoOption(std::string_view name, std::string_view value) = 0;

    /// 抓取当前显示帧（暂停时调用），用于进度条缩略图。不支持时返回空。
    virtual FrameImage grabFrame() { return {}; }

    // ---- 只读状态 ----
    virtual PlayerStatus status() const = 0;
};

} // namespace cpap
