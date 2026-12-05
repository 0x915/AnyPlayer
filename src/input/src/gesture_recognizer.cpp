// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/input/gesture_recognizer.h"

#include <cmath>

namespace cpap {

namespace {

float distance(float x0, float y0, float x1, float y1) {
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    return std::sqrt(dx * dx + dy * dy);
}

} // namespace

void GestureRecognizer::reset() {
    active_ = false;
    longFired_ = false;
    panning_ = false;
    hasPendingTap_ = false;
    hasLastSecondary_ = false;
}

void GestureRecognizer::feed(const InputEvent& event) {
    if (event.device == DeviceClass::Keyboard || event.device == DeviceClass::Gamepad) {
        return;
    }

    // 鼠标只跟踪左键；右键/中键不参与手势合成
    if (event.device == DeviceClass::Mouse && event.phase == InputPhase::Press
        && event.button != PointerButton::Primary) {
        return;
    }

    switch (event.phase) {
    case InputPhase::Press: {
        if (active_ && event.pointerId != pointerId_) {
            break; // 只跟踪第一根手指，多指手势后续版本
        }
        active_ = true;
        pointerId_ = event.pointerId;
        device_ = event.device;
        startX_ = lastX_ = event.x;
        startY_ = lastY_ = event.y;
        downMs_ = event.timeMs;
        longFired_ = false;
        panning_ = false;
        break;
    }
    case InputPhase::Move: {
        if (!active_ || event.pointerId != pointerId_) break;
        lastX_ = event.x;
        lastY_ = event.y;
        if (distance(startX_, startY_, lastX_, lastY_) > kMoveToleranceDp) {
            panning_ = true;
        }
        break;
    }
    case InputPhase::Release: {
        if (!active_ || event.pointerId != pointerId_) break;

        const bool moved = distance(startX_, startY_, event.x, event.y) > kMoveToleranceDp;
        const bool durationOk = (event.timeMs - downMs_) < kLongPressMs;
        const bool isTap = !longFired_ && !panning_ && !moved && durationOk;

        if (isTap) {
            InputEvent tap = event;
            tap.device = device_;
            tap.phase = InputPhase::Press;
            tap.button = PointerButton::Primary;
            tap.tapCount = 1;

            const uint32_t doubleMs = (device_ == DeviceClass::Mouse)
                ? mouseDoubleClickMs_ : kDoubleTapMs;
            const bool isDouble = hasPendingTap_
                && (event.timeMs - pendingTapMs_) <= doubleMs
                && distance(pendingTap_.x, pendingTap_.y, event.x, event.y)
                       <= kDoubleTapDistanceDp;

            if (isDouble) {
                InputEvent dbl = pendingTap_;
                dbl.tapCount = 2;
                dbl.timeMs = event.timeMs;
                hasPendingTap_ = false;
                emitEvent(dbl);
            } else {
                pendingTap_ = tap;
                pendingTapMs_ = event.timeMs;
                hasPendingTap_ = true;
            }
        }

        active_ = false;
        longFired_ = false;
        panning_ = false;
        break;
    }
    case InputPhase::Cancel: {
        if (event.pointerId == pointerId_) {
            active_ = false;
            longFired_ = false;
            panning_ = false;
        }
        break;
    }
    default:
        break;
    }
}

void GestureRecognizer::flushPendingTap() {
    if (!hasPendingTap_) return;
    InputEvent tap = pendingTap_;
    tap.timeMs = pendingTapMs_;
    hasPendingTap_ = false;
    emitEvent(tap);
}

void GestureRecognizer::poll(uint64_t nowMs) {
    // 延迟派发单击（鼠标使用系统双击间隔，触摸使用 300ms）
    if (hasPendingTap_) {
        const uint32_t doubleMs = (pendingTap_.device == DeviceClass::Mouse)
            ? mouseDoubleClickMs_ : kDoubleTapMs;
        if (nowMs - pendingTapMs_ >= doubleMs) {
            InputEvent tap = pendingTap_;
            tap.timeMs = pendingTapMs_;
            hasPendingTap_ = false;
            emitEvent(tap);
        }
    }

    // 长按只对触摸/笔生效
    if (!active_ || longFired_ || panning_ || device_ == DeviceClass::Mouse) return;
    if (nowMs - downMs_ < kLongPressMs) return;

    // 去重：Windows 可能已经由系统合成了右键
    if (hasLastSecondary_ && (nowMs - lastSecondaryMs_) < kSecondaryDedupMs
        && distance(lastSecondaryX_, lastSecondaryY_, startX_, startY_) <= kDoubleTapDistanceDp) {
        longFired_ = true;
        return;
    }

    InputEvent ev;
    ev.device = device_;
    ev.phase = InputPhase::Press;
    ev.pointerId = pointerId_;
    ev.x = startX_;
    ev.y = startY_;
    ev.button = PointerButton::Secondary;
    ev.tapCount = 1;
    ev.timeMs = nowMs;
    ev.pressure = 1.0f;

    longFired_ = true;
    hasLastSecondary_ = true;
    lastSecondaryMs_ = nowMs;
    lastSecondaryX_ = startX_;
    lastSecondaryY_ = startY_;

    emitEvent(ev);
}

} // namespace cpap
