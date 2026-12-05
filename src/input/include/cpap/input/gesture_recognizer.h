// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "cpap/input/input_event.h"

#include <functional>
#include <utility>

namespace cpap {

/// 把原始指针事件合成为语义事件：Tap / DoubleTap / LongPress(=Secondary)。
/// 与平台无关，三平台共用同一套阈值。
///
/// 规则：
///  - 鼠标：左键单击/双击；长按不合成右键（右键直接用右按钮）。
///  - 触摸/笔：单击/双击/长按（长按合成 Secondary）。
///  - 单击延迟 300ms 发出，用于区分双击。
class GestureRecognizer {
public:
    using Emit = std::function<void(const InputEvent&)>;

    void setEmit(Emit callback) { emit_ = std::move(callback); }

    /// 鼠标双击窗口（通常取系统双击间隔 + 余量）；触摸用固定 300ms。
    void setMouseDoubleClickMs(uint32_t ms) { mouseDoubleClickMs_ = ms; }

    /// 取消尚未派发的单击（例如右键菜单打开时）。
    void cancelPendingTap() { hasPendingTap_ = false; }

    /// 立即派发尚未发出的单击（远程语义 tap 不等双击窗口）。
    void flushPendingTap();

    /// 喂入原始指针事件（Mouse/Touch/Pen）。
    void feed(const InputEvent& event);

    /// 由 16ms 定时器驱动：长按判定 + 单击延迟派发。
    void poll(uint64_t nowMs);

    void reset();

    bool active() const { return active_; }

    // 阈值（doc/02 §3）
    static constexpr uint32_t kLongPressMs = 500;
    static constexpr uint32_t kDoubleTapMs = 300;
    static constexpr uint32_t kSecondaryDedupMs = 250;
    static constexpr float kMoveToleranceDp = 8.0f;
    static constexpr float kDoubleTapDistanceDp = 24.0f;

private:
    void emitEvent(const InputEvent& e) { if (emit_) emit_(e); }

    Emit emit_;

    bool active_ = false;
    int pointerId_ = 0;
    DeviceClass device_ = DeviceClass::Touch;
    float startX_ = 0.0f;
    float startY_ = 0.0f;
    float lastX_ = 0.0f;
    float lastY_ = 0.0f;
    uint64_t downMs_ = 0;
    bool longFired_ = false;
    bool panning_ = false;

    bool hasPendingTap_ = false;
    InputEvent pendingTap_{};
    uint64_t pendingTapMs_ = 0;
    uint32_t mouseDoubleClickMs_ = 400;

    bool hasLastSecondary_ = false;
    uint64_t lastSecondaryMs_ = 0;
    float lastSecondaryX_ = 0.0f;
    float lastSecondaryY_ = 0.0f;
};

} // namespace cpap
