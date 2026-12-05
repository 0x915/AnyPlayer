// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/input/input_router.h"

#include "cpap/input/input_scope.h"
#include "cpap/input/remote_event.h"

#include <QDateTime>
#include <QEvent>
#include <QGuiApplication>
#include <QInputDevice>
#include <QInputEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QStyleHints>
#include <QTimer>
#include <QTouchEvent>
#include <QWheelEvent>

#include <cmath>

namespace cpap {

namespace {

Key mapKey(int qtKey) {
    switch (qtKey) {
    case Qt::Key_Escape: return Key::Escape;
    case Qt::Key_Return:
    case Qt::Key_Enter: return Key::Enter;
    case Qt::Key_Space: return Key::Space;
    case Qt::Key_Tab: return Key::Tab;
    case Qt::Key_Backspace: return Key::Backspace;
    case Qt::Key_Delete: return Key::Delete;
    case Qt::Key_Left: return Key::Left;
    case Qt::Key_Right: return Key::Right;
    case Qt::Key_Up: return Key::Up;
    case Qt::Key_Down: return Key::Down;
    case Qt::Key_Home: return Key::Home;
    case Qt::Key_End: return Key::End;
    case Qt::Key_PageUp: return Key::PageUp;
    case Qt::Key_PageDown: return Key::PageDown;
    case Qt::Key_Insert: return Key::Insert;
    case Qt::Key_F1: return Key::F1;
    case Qt::Key_F2: return Key::F2;
    case Qt::Key_F3: return Key::F3;
    case Qt::Key_F4: return Key::F4;
    case Qt::Key_F5: return Key::F5;
    case Qt::Key_F6: return Key::F6;
    case Qt::Key_F7: return Key::F7;
    case Qt::Key_F8: return Key::F8;
    case Qt::Key_F9: return Key::F9;
    case Qt::Key_F10: return Key::F10;
    case Qt::Key_F11: return Key::F11;
    case Qt::Key_F12: return Key::F12;
    case Qt::Key_A: return Key::A;
    case Qt::Key_B: return Key::B;
    case Qt::Key_C: return Key::C;
    case Qt::Key_D: return Key::D;
    case Qt::Key_E: return Key::E;
    case Qt::Key_F: return Key::F;
    case Qt::Key_G: return Key::G;
    case Qt::Key_H: return Key::H;
    case Qt::Key_I: return Key::I;
    case Qt::Key_J: return Key::J;
    case Qt::Key_K: return Key::K;
    case Qt::Key_L: return Key::L;
    case Qt::Key_M: return Key::M;
    case Qt::Key_N: return Key::N;
    case Qt::Key_O: return Key::O;
    case Qt::Key_P: return Key::P;
    case Qt::Key_Q: return Key::Q;
    case Qt::Key_R: return Key::R;
    case Qt::Key_S: return Key::S;
    case Qt::Key_T: return Key::T;
    case Qt::Key_U: return Key::U;
    case Qt::Key_V: return Key::V;
    case Qt::Key_W: return Key::W;
    case Qt::Key_X: return Key::X;
    case Qt::Key_Y: return Key::Y;
    case Qt::Key_Z: return Key::Z;
    case Qt::Key_0: return Key::Digit0;
    case Qt::Key_1: return Key::Digit1;
    case Qt::Key_2: return Key::Digit2;
    case Qt::Key_3: return Key::Digit3;
    case Qt::Key_4: return Key::Digit4;
    case Qt::Key_5: return Key::Digit5;
    case Qt::Key_6: return Key::Digit6;
    case Qt::Key_7: return Key::Digit7;
    case Qt::Key_8: return Key::Digit8;
    case Qt::Key_9: return Key::Digit9;
    case Qt::Key_Comma: return Key::Comma;
    case Qt::Key_Period: return Key::Period;
    case Qt::Key_Slash: return Key::Slash;
    case Qt::Key_Backslash: return Key::Backslash;
    case Qt::Key_Semicolon: return Key::Semicolon;
    case Qt::Key_Apostrophe: return Key::Quote;
    case Qt::Key_BracketLeft: return Key::LeftBracket;
    case Qt::Key_BracketRight: return Key::RightBracket;
    case Qt::Key_Minus: return Key::Minus;
    case Qt::Key_Equal: return Key::Equal;
    case Qt::Key_QuoteLeft: return Key::Backquote;
    case Qt::Key_MediaPlay: return Key::MediaPlayPause;
    case Qt::Key_MediaStop: return Key::MediaStop;
    case Qt::Key_MediaNext: return Key::MediaNext;
    case Qt::Key_MediaPrevious: return Key::MediaPrev;
    case Qt::Key_VolumeUp: return Key::VolumeUp;
    case Qt::Key_VolumeDown: return Key::VolumeDown;
    case Qt::Key_VolumeMute: return Key::VolumeMute;
    case Qt::Key_Menu: return Key::Menu;
    case Qt::Key_Back: return Key::Back;
    case Qt::Key_Forward: return Key::Forward;
    case Qt::Key_Print: return Key::PrintScreen;
    default: return Key::Unknown;
    }
}

Modifiers mapModifiers(Qt::KeyboardModifiers mods, bool hasText) {
    Modifiers out = mod::None;
    if (mods & Qt::ControlModifier) out |= mod::Ctrl;
    if (mods & Qt::AltModifier) out |= mod::Alt;
    if (mods & Qt::ShiftModifier) out |= mod::Shift;
    if (mods & Qt::MetaModifier) out |= mod::Meta;
    if (mods & Qt::GroupSwitchModifier) out |= mod::AltGr;

    // Windows 上 AltGr 表现为 Ctrl+Alt；带可打印文本时归一化为 AltGr。
    if (!(out & mod::AltGr) && (out & mod::Ctrl) && (out & mod::Alt) && hasText) {
        out &= ~(mod::Ctrl | mod::Alt);
        out |= mod::AltGr;
    }
    return out;
}

PointerButton mapButton(Qt::MouseButton button) {
    switch (button) {
    case Qt::LeftButton: return PointerButton::Primary;
    case Qt::RightButton: return PointerButton::Secondary;
    case Qt::MiddleButton: return PointerButton::Tertiary;
    case Qt::BackButton: return PointerButton::Back;
    case Qt::ForwardButton: return PointerButton::Forward;
    default: return PointerButton::None;
    }
}

DeviceClass deviceForMouse(QInputDevice::DeviceType deviceType) {
    switch (deviceType) {
    case QInputDevice::DeviceType::TouchScreen: return DeviceClass::Touch;
    case QInputDevice::DeviceType::Stylus: return DeviceClass::Pen;
    case QInputDevice::DeviceType::Airbrush: return DeviceClass::Pen;
    default: return DeviceClass::Mouse;
    }
}

uint64_t stamp(QEvent* e) {
    if (auto* input = dynamic_cast<QInputEvent*>(e)) {
        const quint64 ts = input->timestamp();
        if (ts != 0) return static_cast<uint64_t>(ts);
    }
    return static_cast<uint64_t>(QDateTime::currentMSecsSinceEpoch());
}

// 远程注入通过线程内作用域标记；真实系统事件没有。
InputOrigin originForEvent() {
    const RemoteEventScope& scope = remoteEventScope();
    return scope.active ? scope.origin : InputOrigin::Native;
}

uint64_t timeForEvent(QEvent* e) {
    const RemoteEventScope& scope = remoteEventScope();
    if (scope.active && scope.timeMs > 0)
        return scope.timeMs;
    return stamp(e);
}

QString remoteDeviceForEvent() {
    const RemoteEventScope& scope = remoteEventScope();
    return scope.active ? scope.device : QString();
}

} // namespace

InputRouter::InputRouter(QObject* parent) : QObject(parent) {
    map_ = ActionMap::createDefault();
    contexts_.reset();

    gestures_.setEmit([this](const InputEvent& event) {
        InputScope* scope = gestureScope_.data();
        if (!scope) return;

        QString trigger;
        if (event.button == PointerButton::Secondary) {
            trigger = (event.device == DeviceClass::Touch || event.device == DeviceClass::Pen)
                ? QStringLiteral("LongPress")
                : QStringLiteral("Secondary");
            if (scope->actionFor(trigger).isEmpty())
                trigger = QStringLiteral("Secondary");
        } else if (event.tapCount >= 2) {
            trigger = QStringLiteral("DoubleTap");
        } else {
            trigger = QStringLiteral("Primary");
        }

        const QString action = scope->actionFor(trigger);
        if (!action.isEmpty()) {
            lastAction_ = action;
            lastScope_ = scope->scopeId();
            lastTrigger_ = trigger;
            emit scope->triggered(action, trigger, QPointF(event.x, event.y));
        }

        // 主键的单击/双击已经派发，作用域结束；长按的 Secondary 在释放后再清
        if (event.button == PointerButton::Primary)
            gestureScope_ = nullptr;
    });

    if (auto* hints = QGuiApplication::styleHints()) {
        gestures_.setMouseDoubleClickMs(
            static_cast<uint32_t>(hints->mouseDoubleClickInterval()) + 60);
    }

    gestureTimer_ = new QTimer(this);
    gestureTimer_->setInterval(16);
    gestureTimer_->setTimerType(Qt::CoarseTimer);
    QObject::connect(gestureTimer_, &QTimer::timeout, this, [this] {
        pump(static_cast<uint64_t>(QDateTime::currentMSecsSinceEpoch()));
    });
    gestureTimer_->start();
}

InputRouter::~InputRouter() = default;

void InputRouter::install(QQuickWindow* window) {
    if (window_ == window) return;
    if (window_) window_->removeEventFilter(this);
    window_ = window;
    if (window_) window_->installEventFilter(this);
}

void InputRouter::setActionMap(ActionMap map) {
    map_ = std::move(map);
}

void InputRouter::pump(uint64_t nowMs) {
    gestures_.poll(nowMs);
}

void InputRouter::flushPendingGesture() {
    gestures_.flushPendingTap();
}

SubmitResult InputRouter::submit(const InputEvent& event, InputOrigin origin) {
    InputEvent ev = event;
    ev.origin = origin;

    if (origin == InputOrigin::Native)
        updateProfileFor(ev);

    if (origin != InputOrigin::Replay) {
        if (ev.phase == InputPhase::Press || ev.phase == InputPhase::Scroll)
            emit activity();
        else if (ev.phase == InputPhase::Move && ev.device == DeviceClass::Mouse)
            emit activity();
    }

    switch (ev.device) {
    case DeviceClass::Keyboard:
        return submitKey(ev);
    case DeviceClass::Gamepad:
        return submitGamepad(ev);
    case DeviceClass::Mouse:
    case DeviceClass::Touch:
    case DeviceClass::Pen:
        if (ev.phase == InputPhase::Scroll)
            return submitWheel(ev, origin);
        return submitPointer(ev, origin);
    }
    return {};
}

SubmitResult InputRouter::submitKey(const InputEvent& ev) {
    if (contexts_.topSwallowsKeys())
        return {};

    // 组件级键盘槽：焦点所在组件声明 capturesKeys 时，优先由该组件消费
    if (ev.phase == InputPhase::Press && window_) {
        InputScope* keyScope = InputScope::forItem(window_->activeFocusItem());
        if (keyScope && keyScope->capturesKeys()) {
            lastAction_.clear();
            lastScope_ = keyScope->scopeId();
            lastTrigger_ = QStringLiteral("Key");
            return {!keyScope->propagateUnhandled(), QString(), lastScope_, lastTrigger_};
        }
    }

    if (ev.phase == InputPhase::Press) {
        const auto action = map_.match(ev, contexts_);
        if (action) {
            emitAction(*action);
            return {true, lastAction_, QString(), QString()};
        }
    }
    return {};
}

SubmitResult InputRouter::submitGamepad(const InputEvent& ev) {
    if (ev.phase != InputPhase::Press) return {};
    const auto action = map_.match(ev, contexts_);
    if (action) {
        emitAction(*action);
        return {true, lastAction_, QString(), QString()};
    }
    return {};
}

SubmitResult InputRouter::submitPointer(const InputEvent& ev, InputOrigin origin) {
    if (!window_) return {};

    const QPointF pos(ev.x, ev.y);
    const bool isTouch = ev.device == DeviceClass::Touch || ev.device == DeviceClass::Pen;

    if (ev.phase == InputPhase::Press || ev.phase == InputPhase::Move)
        emit pointerMoved(ev.x, ev.y);

    // 窗口边缘留白只对真实输入生效；远程输入需要能命中任意位置。
    if (origin == InputOrigin::Native && ev.device == DeviceClass::Mouse
        && ev.phase == InputPhase::Press) {
        const qreal margin = 6.0;
        const qreal w = window_->width();
        const qreal h = window_->height();
        if (w > 0.0 && h > 0.0
            && (ev.x < margin || ev.y < margin
                || ev.x > w - margin || ev.y > h - margin)) {
            return {};
        }
    }

    if (ev.phase == InputPhase::Cancel) {
        gestures_.reset();
        gestureScope_ = nullptr;
        return {};
    }

    if (ev.phase == InputPhase::Move) {
        if (gestureScope_)
            gestures_.feed(ev);
        return {};
    }

    if (ev.phase == InputPhase::Release) {
        if (gestureScope_ && (ev.button == PointerButton::Primary || isTouch)) {
            InputScope* scope = gestureScope_.data();
            const QString scopeId = scope ? scope->scopeId() : QString();
            gestures_.feed(ev);
            return {true, QString(), scopeId, QString()};
        }
        return {};
    }

    if (ev.phase != InputPhase::Press) return {};

    // 多指序列：第一根手指已确定作用域，后续手指只喂给手势层（识别器只跟踪第一指）。
    if (isTouch && gestureScope_ && gestures_.active()) {
        gestures_.feed(ev);
        return {true, QString(), gestureScope_->scopeId(), QString()};
    }

    InputScope* scope = InputScope::topmostAt(pos);
    if (!scope || !scope->capturesPointer())
        return {};

    if (ev.button == PointerButton::Secondary) {
        if (!scope->capturesTrigger(QStringLiteral("Secondary")))
            return {};
        gestures_.cancelPendingTap();
        const QString action = scope->actionFor(QStringLiteral("Secondary"));
        lastScope_ = scope->scopeId();
        lastTrigger_ = QStringLiteral("Secondary");
        if (!action.isEmpty()) {
            lastAction_ = action;
            emit scope->triggered(action, QStringLiteral("Secondary"), pos);
            return {true, action, lastScope_, lastTrigger_};
        }
        lastAction_.clear();
        return {!scope->propagateUnhandled(), QString(), lastScope_, lastTrigger_};
    }

    if (ev.button == PointerButton::Primary || isTouch) {
        if (!scope->capturesTrigger(QStringLiteral("Primary"))
            && !scope->capturesTrigger(QStringLiteral("DoubleTap"))
            && !scope->capturesTrigger(QStringLiteral("LongPress"))) {
            return {};
        }
        gestureScope_ = scope;
        gestures_.feed(ev);
        return {true, QString(), scope->scopeId(), QString()};
    }

    return {};
}

SubmitResult InputRouter::submitWheel(const InputEvent& ev, InputOrigin origin) {
    Q_UNUSED(origin);
    if (!window_) return {};

    const QPointF pos(ev.x, ev.y);
    InputScope* scope = InputScope::topmostAt(pos);
    if (!scope || !scope->capturesPointer())
        return {};

    QString trigger;
    if (std::abs(ev.scrollY) >= std::abs(ev.scrollX))
        trigger = ev.scrollY > 0 ? QStringLiteral("WheelUp") : QStringLiteral("WheelDown");
    else
        trigger = ev.scrollX > 0 ? QStringLiteral("WheelRight") : QStringLiteral("WheelLeft");

    if (!scope->capturesTrigger(trigger))
        return {};

    const QString action = scope->actionFor(trigger);
    lastScope_ = scope->scopeId();
    lastTrigger_ = trigger;
    if (!action.isEmpty()) {
        lastAction_ = action;
        emit scope->triggered(action, trigger, pos);
        return {true, action, lastScope_, lastTrigger_};
    }
    lastAction_.clear();
    return {!scope->propagateUnhandled(), QString(), lastScope_, lastTrigger_};
}

void InputRouter::clearLastAction() {
    lastAction_.clear();
    lastScope_.clear();
    lastTrigger_.clear();
}

void InputRouter::emitAction(ActionId action) {
    if (action == ActionId::None) return;
    lastAction_ = QString::fromLatin1(toString(action));
    lastScope_.clear();
    lastTrigger_.clear();
    qInfo() << "[cpap] action" << toString(action);
    emit actionTriggered(static_cast<int>(action));
}

void InputRouter::updateProfileFor(const InputEvent& event) {
    bool changed = false;
    switch (event.device) {
    case DeviceClass::Keyboard:
        if (!profile_.hasKeyboard) { profile_.hasKeyboard = true; changed = true; }
        break;
    case DeviceClass::Mouse:
        if (!profile_.hasPointer) { profile_.hasPointer = true; changed = true; }
        break;
    case DeviceClass::Touch:
        if (!profile_.hasTouch) { profile_.hasTouch = true; changed = true; }
        if (profile_.maxTouchPoints < 1) { profile_.maxTouchPoints = 1; changed = true; }
        break;
    case DeviceClass::Pen:
        if (!profile_.hasPen) { profile_.hasPen = true; changed = true; }
        break;
    case DeviceClass::Gamepad:
        if (!profile_.hasGamepad) { profile_.hasGamepad = true; changed = true; }
        break;
    }
    if (changed) emit deviceProfileChanged();
    emit deviceUsed(static_cast<int>(event.device));
}

bool InputRouter::eventFilter(QObject* watched, QEvent* event) {
    if (watched != window_) return QObject::eventFilter(watched, event);

    switch (event->type()) {
    case QEvent::KeyPress:
    case QEvent::KeyRelease: {
        auto* keyEvent = static_cast<QKeyEvent*>(event);
        if (keyEvent->isAutoRepeat() && event->type() == QEvent::KeyRelease)
            return true;

        InputEvent ev;
        ev.device = DeviceClass::Keyboard;
        ev.phase = event->type() == QEvent::KeyPress ? InputPhase::Press : InputPhase::Release;
        ev.key = mapKey(keyEvent->key());
        ev.scanCode = static_cast<uint32_t>(keyEvent->nativeScanCode());
        ev.mods = mapModifiers(keyEvent->modifiers(), !keyEvent->text().isEmpty());
        ev.repeat = keyEvent->isAutoRepeat();
        ev.timeMs = timeForEvent(event);
        ev.origin = originForEvent();

        return submit(ev, ev.origin).consumed;
    }
    case QEvent::ShortcutOverride:
        // 让 TextField 自己消费
        return false;

    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick: {
        auto* mouse = static_cast<QMouseEvent*>(event);
        InputEvent ev;
        ev.device = deviceForMouse(mouse->device() ? mouse->device()->type()
                                                    : QInputDevice::DeviceType::Mouse);
        const QString remoteDevice = remoteDeviceForEvent();
        if (remoteDevice == QLatin1String("touch")) ev.device = DeviceClass::Touch;
        else if (remoteDevice == QLatin1String("pen")) ev.device = DeviceClass::Pen;
        ev.phase = event->type() == QEvent::MouseButtonRelease ? InputPhase::Release
                                                               : InputPhase::Press;
        ev.x = static_cast<float>(mouse->position().x());
        ev.y = static_cast<float>(mouse->position().y());
        ev.button = mapButton(mouse->button());
        ev.tapCount = event->type() == QEvent::MouseButtonDblClick ? 2 : 1;
        ev.mods = mapModifiers(mouse->modifiers(), false);
        ev.timeMs = timeForEvent(event);
        ev.pointerId = 0;
        ev.origin = originForEvent();

        return submit(ev, ev.origin).consumed;
    }
    case QEvent::MouseMove: {
        auto* mouse = static_cast<QMouseEvent*>(event);
        InputEvent ev;
        ev.device = deviceForMouse(mouse->device() ? mouse->device()->type()
                                                    : QInputDevice::DeviceType::Mouse);
        const QString remoteDevice = remoteDeviceForEvent();
        if (remoteDevice == QLatin1String("touch")) ev.device = DeviceClass::Touch;
        else if (remoteDevice == QLatin1String("pen")) ev.device = DeviceClass::Pen;
        ev.phase = InputPhase::Move;
        ev.x = static_cast<float>(mouse->position().x());
        ev.y = static_cast<float>(mouse->position().y());
        ev.timeMs = timeForEvent(event);
        ev.origin = originForEvent();
        submit(ev, ev.origin);
        return false;
    }
    case QEvent::Wheel: {
        auto* wheel = static_cast<QWheelEvent*>(event);
        InputEvent ev;
        ev.device = DeviceClass::Mouse;
        ev.phase = InputPhase::Scroll;
        ev.x = static_cast<float>(wheel->position().x());
        ev.y = static_cast<float>(wheel->position().y());
        ev.scrollX = static_cast<float>(wheel->angleDelta().x()) / 120.0f;
        ev.scrollY = static_cast<float>(wheel->angleDelta().y()) / 120.0f;
        if (ev.scrollY == 0.0f && ev.scrollX == 0.0f) {
            ev.scrollX = static_cast<float>(wheel->pixelDelta().x()) / 40.0f;
            ev.scrollY = static_cast<float>(wheel->pixelDelta().y()) / 40.0f;
        }
        ev.timeMs = timeForEvent(event);
        ev.origin = originForEvent();
        return submit(ev, ev.origin).consumed;
    }
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd:
    case QEvent::TouchCancel: {
        auto* touch = static_cast<QTouchEvent*>(event);

        if (event->type() == QEvent::TouchBegin) {
            if (touch->points().isEmpty()) return false;
            InputScope* scope = InputScope::topmostAt(touch->points().first().position());
            if (!scope || !scope->capturesPointer()) {
                gestureScope_ = nullptr;
                return false;
            }
            if (!scope->capturesTrigger(QStringLiteral("Primary"))
                && !scope->capturesTrigger(QStringLiteral("DoubleTap"))
                && !scope->capturesTrigger(QStringLiteral("LongPress"))) {
                gestureScope_ = nullptr;
                return false;
            }
        }
        if (!gestureScope_ && event->type() != QEvent::TouchBegin)
            return false;

        bool consumed = false;
        for (const QEventPoint& point : touch->points()) {
            InputEvent ev;
            ev.device = DeviceClass::Touch;
            ev.pointerId = static_cast<int>(point.id());
            ev.x = static_cast<float>(point.position().x());
            ev.y = static_cast<float>(point.position().y());
            ev.pressure = point.pressure();
            ev.timeMs = timeForEvent(event);
            ev.origin = originForEvent();

            if (event->type() == QEvent::TouchCancel) {
                ev.phase = InputPhase::Cancel;
            } else if (point.state() == QEventPoint::State::Pressed) {
                ev.phase = InputPhase::Press;
            } else if (point.state() == QEventPoint::State::Released) {
                ev.phase = InputPhase::Release;
            } else {
                ev.phase = InputPhase::Move;
            }

            consumed = submit(ev, ev.origin).consumed || consumed;
        }
        if (event->type() == QEvent::TouchCancel) {
            gestures_.reset();
            gestureScope_ = nullptr;
        } else if (event->type() == QEvent::TouchEnd) {
            // 一次触摸序列结束；下一个序列重新做作用域命中测试
            gestureScope_ = nullptr;
        }
        return consumed;
    }
    default:
        break;
    }

    return QObject::eventFilter(watched, event);
}

void InputRouter::onGamepadEvent(const GamepadEvent& event) {
    InputEvent ev;
    ev.device = DeviceClass::Gamepad;
    ev.gamepadId = event.deviceId;
    ev.gamepadType = event.type;
    ev.timeMs = event.timeMs;
    ev.origin = InputOrigin::Native;

    if (event.hasButton) {
        ev.phase = event.pressed ? InputPhase::Press : InputPhase::Release;
        ev.gamepadButton = event.button;
    } else if (event.hasAxis) {
        ev.phase = InputPhase::Move;
        ev.gamepadAxis = event.axis;
        ev.axisValue = event.value;
    }

    if (ev.phase != InputPhase::Press) return;

    submit(ev, InputOrigin::Native);
}

void InputRouter::onGamepadConnected(int, GamepadType type) {
    profile_.hasGamepad = true;
    profile_.gamepadType = type;
    emit deviceProfileChanged();
}

void InputRouter::onGamepadDisconnected(int) {
    profile_.hasGamepad = false;
    emit deviceProfileChanged();
}

} // namespace cpap