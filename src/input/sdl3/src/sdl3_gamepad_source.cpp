// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/input/sdl3/sdl3_gamepad_source.h"

#include <SDL3/SDL.h>

#include <QTimer>

#include <cmath>

namespace cpap {

namespace {

constexpr float kStickDeadzone = 0.15f;
constexpr float kTriggerThreshold = 0.5f;

GamepadType mapType(SDL_GamepadType type) {
    switch (type) {
    case SDL_GAMEPAD_TYPE_XBOX360:
    case SDL_GAMEPAD_TYPE_XBOXONE:
        return GamepadType::Xbox;
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5:
        return GamepadType::PlayStation;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return GamepadType::Nintendo;
    default:
        return GamepadType::Generic;
    }
}

bool mapButton(SDL_GamepadButton button, GamepadButton* out) {
    switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH:        *out = GamepadButton::South; return true;
    case SDL_GAMEPAD_BUTTON_EAST:         *out = GamepadButton::East; return true;
    case SDL_GAMEPAD_BUTTON_WEST:         *out = GamepadButton::West; return true;
    case SDL_GAMEPAD_BUTTON_NORTH:        *out = GamepadButton::North; return true;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:*out = GamepadButton::LeftBumper; return true;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:*out = GamepadButton::RightBumper; return true;
    case SDL_GAMEPAD_BUTTON_BACK:         *out = GamepadButton::Back; return true;
    case SDL_GAMEPAD_BUTTON_START:        *out = GamepadButton::Start; return true;
    case SDL_GAMEPAD_BUTTON_GUIDE:        *out = GamepadButton::Guide; return true;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:   *out = GamepadButton::LeftStick; return true;
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:  *out = GamepadButton::RightStick; return true;
    case SDL_GAMEPAD_BUTTON_DPAD_UP:      *out = GamepadButton::DpadUp; return true;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:    *out = GamepadButton::DpadDown; return true;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:    *out = GamepadButton::DpadLeft; return true;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:   *out = GamepadButton::DpadRight; return true;
    default:
        return false;
    }
}

bool mapAxis(SDL_GamepadAxis axis, GamepadAxis* out) {
    switch (axis) {
    case SDL_GAMEPAD_AXIS_LEFTX:  *out = GamepadAxis::LeftX; return true;
    case SDL_GAMEPAD_AXIS_LEFTY:  *out = GamepadAxis::LeftY; return true;
    case SDL_GAMEPAD_AXIS_RIGHTX: *out = GamepadAxis::RightX; return true;
    case SDL_GAMEPAD_AXIS_RIGHTY: *out = GamepadAxis::RightY; return true;
    default:
        return false;
    }
}

float normalizeStick(Sint16 raw, float deadzone) {
    float value = static_cast<float>(raw) / 32767.0f;
    if (value < 0.0f) value = static_cast<float>(raw) / 32768.0f;
    if (std::abs(value) < deadzone) return 0.0f;
    return value;
}

} // namespace

Sdl3GamepadSource::Sdl3GamepadSource(QObject* parent) : QObject(parent) {}

Sdl3GamepadSource::~Sdl3GamepadSource() {
    stop();
    if (initialized_) {
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    }
}

void Sdl3GamepadSource::setSink(IGamepadSink* sink) {
    sink_ = sink;
}

bool Sdl3GamepadSource::start() {
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
        return false;
    }
    initialized_ = true;

    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (ids) {
        for (int i = 0; i < count; ++i) {
            openPad(static_cast<int>(ids[i]));
        }
        SDL_free(ids);
    }

    if (!timer_) {
        timer_ = new QTimer(this);
        timer_->setInterval(8);
        timer_->setTimerType(Qt::CoarseTimer);
        QObject::connect(timer_, &QTimer::timeout, this, [this] { poll(); });
    }
    timer_->start();
    return true;
}

void Sdl3GamepadSource::stop() {
    if (timer_) timer_->stop();
    for (auto& [id, pad] : pads_) {
        SDL_CloseGamepad(pad);
    }
    pads_.clear();
    triggerState_.clear();
}

void Sdl3GamepadSource::openPad(int deviceId) {
    if (pads_.count(deviceId)) return;
    SDL_Gamepad* pad = SDL_OpenGamepad(static_cast<SDL_JoystickID>(deviceId));
    if (!pad) return;
    pads_[deviceId] = pad;
    if (sink_) sink_->onGamepadConnected(deviceId, mapType(SDL_GetGamepadType(pad)));
}

void Sdl3GamepadSource::closePad(int deviceId) {
    auto it = pads_.find(deviceId);
    if (it == pads_.end()) return;
    SDL_CloseGamepad(it->second);
    pads_.erase(it);
    triggerState_.erase(deviceId);
    if (sink_) sink_->onGamepadDisconnected(deviceId);
}

void Sdl3GamepadSource::emitButton(int deviceId, GamepadButton button, bool pressed) {
    if (!sink_) return;
    GamepadEvent event;
    event.deviceId = deviceId;
    event.type = pads_.count(deviceId) ? mapType(SDL_GetGamepadType(pads_[deviceId]))
                                       : GamepadType::Generic;
    event.hasButton = true;
    event.button = button;
    event.pressed = pressed;
    event.timeMs = SDL_GetTicks();
    sink_->onGamepadEvent(event);
}

void Sdl3GamepadSource::emitAxis(int deviceId, GamepadAxis axis, float value) {
    if (!sink_) return;
    GamepadEvent event;
    event.deviceId = deviceId;
    event.type = pads_.count(deviceId) ? mapType(SDL_GetGamepadType(pads_[deviceId]))
                                       : GamepadType::Generic;
    event.hasAxis = true;
    event.axis = axis;
    event.value = value;
    event.timeMs = SDL_GetTicks();
    sink_->onGamepadEvent(event);
}

void Sdl3GamepadSource::poll() {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_EVENT_GAMEPAD_ADDED:
            openPad(static_cast<int>(event.gdevice.which));
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            closePad(static_cast<int>(event.gdevice.which));
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP: {
            const int id = static_cast<int>(event.gbutton.which);
            GamepadButton button;
            if (mapButton(static_cast<SDL_GamepadButton>(event.gbutton.button), &button)) {
                emitButton(id, button, event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
            }
            break;
        }
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
            const int id = static_cast<int>(event.gaxis.which);
            const auto axis = static_cast<SDL_GamepadAxis>(event.gaxis.axis);
            if (axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
                const bool pressed = event.gaxis.value > 0;
                const float value = static_cast<float>(event.gaxis.value) / 32767.0f;
                const bool nowDown = value >= kTriggerThreshold;
                bool& wasDown = triggerState_[id * 2 + (axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)];
                if (nowDown != wasDown) {
                    wasDown = nowDown;
                    emitButton(id,
                               axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? GamepadButton::LeftTrigger
                                                                     : GamepadButton::RightTrigger,
                               nowDown);
                }
                (void)pressed;
                break;
            }
            GamepadAxis mapped;
            if (mapAxis(axis, &mapped)) {
                emitAxis(id, mapped, normalizeStick(event.gaxis.value, kStickDeadzone));
            }
            break;
        }
        default:
            break;
        }
    }
}

} // namespace cpap
