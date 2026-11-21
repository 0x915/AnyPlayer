// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "cpap/input/input_event.h"

#include <functional>
#include <utility>

namespace cpap {

/// 把原始指针事件合成为语义事件：Tap / DoubleTap / LongPress(=Secondary)。
/// 与平台无关，三平台共用同一套阈值。
class GestureRecognizer {
public:
    using Emit = std::function<void(const InputEvent&)>;

    void setEmit(Emit callback) { emit_ = std::move(callback); }

    /// 喂入原始指针事件（Mouse/Touch/Pen）。
    void feed(const InputEvent& event);

    /// 由 16ms 定时器驱动，用于长按判定。
    void poll(uint64_t nowMs);

    void reset();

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

    bool hasLastTap_ = false;
    uint64_t lastTapMs_ = 0;
    float lastTapX_ = 0.0f;
    float lastTapY_ = 0.0f;

    bool hasLastSecondary_ = false;
    uint64_t lastSecondaryMs_ = 0;
    float lastSecondaryX_ = 0.0f;
    float lastSecondaryY_ = 0.0f;
};

} // namespace cpap
