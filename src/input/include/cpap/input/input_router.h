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
#include <QString>

class QQuickWindow;
class QTimer;

namespace cpap {

class InputScope;

/// 一次输入提交的结果。远程控制用它告诉调用方命中了什么。
struct SubmitResult {
    bool consumed = false;
    QString action;
    QString scope;
    QString trigger;
};

/// Qt 事件 / 远程 HTTP / 回放 → 归一化输入 → 手势 → ActionMap。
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

    /// 唯一输入入口：Qt 适配器、HTTP 远程、回放都走这里。
    /// Remote/Replay 不更新 DeviceProfile，避免改变 UI 尺寸与焦点提示。
    SubmitResult submit(const InputEvent& event,
                        InputOrigin origin = InputOrigin::Native);

    /// 手势时钟。QTimer 与回放/远程长按共用同一入口。
    void pump(uint64_t nowMs);

    /// 立即派发尚未发出的单击（远程语义 tap 不等双击窗口）。
    void flushPendingGesture();

    /// 最近一次派发的动作/作用域/触发类型（供远程响应与调试）。
    QString lastAction() const { return lastAction_; }
    QString lastScope() const { return lastScope_; }
    QString lastTrigger() const { return lastTrigger_; }
    void clearLastAction();

    QQuickWindow* window() const { return window_; }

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
    SubmitResult submitKey(const InputEvent& event);
    SubmitResult submitGamepad(const InputEvent& event);
    SubmitResult submitPointer(const InputEvent& event, InputOrigin origin);
    SubmitResult submitWheel(const InputEvent& event, InputOrigin origin);
    void updateProfileFor(const InputEvent& event);
    void emitAction(ActionId action);

    QString lastAction_;
    QString lastScope_;
    QString lastTrigger_;

    ActionMap map_;
    ContextStack contexts_;
    GestureRecognizer gestures_;
    DeviceProfile profile_{};
    QPointer<InputScope> gestureScope_;
    QQuickWindow* window_ = nullptr;
    QTimer* gestureTimer_ = nullptr;
};

} // namespace cpap
