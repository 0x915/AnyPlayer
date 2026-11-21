// SPDX-License-Identifier: LGPL-2.1-or-later
// 桌面手柄适配器（Windows / Linux）：SDL3 → GamepadEvent。
#pragma once

#include "cpap/core/gamepad_source.h"

#include <QObject>

#include <map>

class QTimer;
struct SDL_Gamepad;

namespace cpap {

class Sdl3GamepadSource : public QObject, public IGamepadSource {
    Q_OBJECT
public:
    explicit Sdl3GamepadSource(QObject* parent = nullptr);
    ~Sdl3GamepadSource() override;

    void setSink(IGamepadSink* sink) override;
    bool start() override;
    void stop() override;

private:
    void poll();
    void openPad(int deviceId);
    void closePad(int deviceId);
    void emitButton(int deviceId, GamepadButton button, bool pressed);
    void emitAxis(int deviceId, GamepadAxis axis, float value);

    IGamepadSink* sink_ = nullptr;
    QTimer* timer_ = nullptr;
    bool initialized_ = false;
    std::map<int, SDL_Gamepad*> pads_;
    std::map<int, bool> triggerState_;
};

} // namespace cpap
