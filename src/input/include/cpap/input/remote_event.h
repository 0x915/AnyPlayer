// SPDX-License-Identifier: LGPL-2.1-or-later
// 远程注入的旁路标记：QEvent 不是 QObject，没有动态属性，
// 因此用线程内作用域在 sendEvent 前设置、sendEvent 后恢复。
#pragma once

#include "cpap/input/input_event.h"

#include <QString>

namespace cpap {

struct RemoteEventScope {
    bool active = false;
    InputOrigin origin = InputOrigin::Remote;
    QString device;
    uint64_t timeMs = 0;
};

RemoteEventScope& remoteEventScope();

class RemoteEventGuard {
public:
    explicit RemoteEventGuard(InputOrigin origin, QString device = QString(),
                              uint64_t timeMs = 0);
    ~RemoteEventGuard();

    RemoteEventGuard(const RemoteEventGuard&) = delete;
    RemoteEventGuard& operator=(const RemoteEventGuard&) = delete;

private:
    RemoteEventScope previous_;
};

} // namespace cpap
