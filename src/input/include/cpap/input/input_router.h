// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "cpap/core/gamepad_source.h"
#include "cpap/input/action.h"
#include "cpap/input/action_map.h"
#include "cpap/input/context_stack.h"
#include "cpap/input/gesture_recognizer.h"
#include "cpap/input/input_event.h"

#include <QObject>
#include <QPointF>
#include <QPointer>

class QQuickWindow;
class QTimer;

namespace cpap {

class InputScope;

/// Qt 事件 → 归一化输入 → 手势 → ActionMap。
/// 这里只做归一化与派发，不含任何平台判断。
class InputRouter : public QObject, public IGamepadSink {
    Q_OBJECT
public:
    explicit InputRouter(QObject* parent = nullptr);
    ~InputRouter() override;

    void install(QQuickWindow* window);
    void setActionMap(ActionMap map);

    ContextStack& contexts() { return contexts_; }
    const ContextStack& contexts() const { return contexts_; }

    const DeviceProfile& profile() const { return profile_; }

    /// 由平台手柄适配器回调。
    void onGamepadEvent(const GamepadEvent& event) override;
    void onGamepadConnected(int deviceId, GamepadType type) override;
    void onGamepadDisconnected(int deviceId) override;

signals:
    void actionTriggered(int action);
    void deviceProfileChanged();
    void deviceUsed(int deviceClass);
    void activity();
    void pointerMoved(qreal x, qreal y);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void feedPointer(const InputEvent& event, bool insideVideo);
    void dispatch(const InputEvent& event);
    void updateProfileFor(const InputEvent& event);
    void emitAction(ActionId action);

    ActionMap map_;
    ContextStack contexts_;
    GestureRecognizer gestures_;
    DeviceProfile profile_{};
    QPointer<InputScope> gestureScope_;
    QQuickWindow* window_ = nullptr;
    QTimer* gestureTimer_ = nullptr;
};

} // namespace cpap
