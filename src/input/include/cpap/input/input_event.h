// SPDX-License-Identifier: LGPL-2.1-or-later
// 归一化输入事件：业务代码能看到的世界里没有平台，只有设备。
#pragma once

#include "cpap/core/gamepad_source.h"

#include <cstdint>

namespace cpap {

enum class DeviceClass {
    Keyboard,
    Mouse,
    Touch,
    Pen,
    Gamepad,
};

/// 事件来源。远程/回放事件不参与设备能力探测，避免改变 UI 尺寸与焦点提示。
enum class InputOrigin {
    Native,
    Remote,
    Replay,
};

enum class InputPhase {
    Press,
    Release,
    Move,
    Hover,
    Cancel,
    Scroll,
};

enum class PointerButton {
    None,
    Primary,
    Secondary,
    Tertiary,
    Back,
    Forward,
};

enum class Key {
    Unknown = 0,
    Escape, Enter, Space, Tab, Backspace, Delete,
    Left, Right, Up, Down, Home, End, PageUp, PageDown,
    Insert,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
    A, B, C, D, E, F, G, H, I, J, K, L, M,
    N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Digit0, Digit1, Digit2, Digit3, Digit4,
    Digit5, Digit6, Digit7, Digit8, Digit9,
    Comma, Period, Slash, Backslash, Semicolon, Quote,
    LeftBracket, RightBracket, Minus, Equal, Backquote,
    MediaPlayPause, MediaStop, MediaNext, MediaPrev,
    VolumeUp, VolumeDown, VolumeMute, Menu,
    Back, Forward,
    PrintScreen,
};

using Modifiers = uint32_t;

namespace mod {
inline constexpr Modifiers None  = 0;
inline constexpr Modifiers Ctrl   = 1u << 0;
inline constexpr Modifiers Alt    = 1u << 1;
inline constexpr Modifiers Shift  = 1u << 2;
inline constexpr Modifiers Meta   = 1u << 3;
inline constexpr Modifiers AltGr  = 1u << 4;
} // namespace mod

struct InputEvent {
    DeviceClass device = DeviceClass::Keyboard;
    InputPhase phase = InputPhase::Press;
    InputOrigin origin = InputOrigin::Native;

    // 指针
    int pointerId = 0;
    float x = 0.0f;
    float y = 0.0f;
    PointerButton button = PointerButton::None;
    float scrollX = 0.0f;
    float scrollY = 0.0f;
    uint8_t tapCount = 1;
    float pressure = 1.0f;

    // 键盘
    Key key = Key::Unknown;
    uint32_t scanCode = 0;
    Modifiers mods = mod::None;
    bool repeat = false;

    // 手柄
    GamepadButton gamepadButton = GamepadButton::South;
    GamepadAxis gamepadAxis = GamepadAxis::LeftX;
    float axisValue = 0.0f;
    int gamepadId = 0;
    GamepadType gamepadType = GamepadType::Generic;

    uint64_t timeMs = 0;
};

/// 运行时设备能力。只影响提示与尺寸，不影响功能是否存在。
struct DeviceProfile {
    bool hasKeyboard = true;
    bool hasPointer = true;
    bool hasTouch = false;
    bool hasPen = false;
    bool hasGamepad = false;
    int maxTouchPoints = 0;
    GamepadType gamepadType = GamepadType::Generic;
};

} // namespace cpap
