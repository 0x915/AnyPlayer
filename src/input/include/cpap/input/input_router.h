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
#include <QRectF>

class QQuickWindow;
class QTimer;

namespace cpap {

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

    /// 视频区域（窗口坐标），只有落在其中的指针事件才进行手势合成。
    void setVideoRect(const QRectF& rect);
    QRectF videoRect() const { return videoRect_; }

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
    QRectF videoRect_;
    QQuickWindow* window_ = nullptr;
    QTimer* gestureTimer_ = nullptr;
};

} // namespace cpap
