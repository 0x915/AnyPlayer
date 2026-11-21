// SPDX-License-Identifier: LGPL-2.1-or-later
// 手柄契约：桌面由 SDL3 适配，Android 由原生 InputDevice 适配（不依赖 Qt）
#pragma once

#include <cstdint>

namespace cpap {

enum class GamepadType {
    Generic,
    Xbox,
    PlayStation,
    Nintendo,
};

enum class GamepadButton {
    South,
    East,
    West,
    North,
    LeftBumper,
    RightBumper,
    LeftTrigger,
    RightTrigger,
    Back,
    Start,
    Guide,
    LeftStick,
    RightStick,
    DpadUp,
    DpadDown,
    DpadLeft,
    DpadRight,
};

enum class GamepadAxis {
    LeftX,
    LeftY,
    RightX,
    RightY,
};

struct GamepadEvent {
    int deviceId = 0;
    GamepadType type = GamepadType::Generic;
    bool hasButton = false;
    GamepadButton button = GamepadButton::South;
    bool pressed = false;
    bool hasAxis = false;
    GamepadAxis axis = GamepadAxis::LeftX;
    float value = 0.0f;
    uint64_t timeMs = 0;
};

class IGamepadSink {
public:
    virtual ~IGamepadSink() = default;
    virtual void onGamepadEvent(const GamepadEvent& event) = 0;
    virtual void onGamepadConnected(int deviceId, GamepadType type) = 0;
    virtual void onGamepadDisconnected(int deviceId) = 0;
};

class IGamepadSource {
public:
    virtual ~IGamepadSource() = default;
    virtual void setSink(IGamepadSink* sink) = 0;
    virtual bool start() = 0;
    virtual void stop() = 0;
};

} // namespace cpap
