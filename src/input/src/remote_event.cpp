// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/input/remote_event.h"

#include <utility>

namespace cpap {

namespace {
thread_local RemoteEventScope g_scope;
}

RemoteEventScope& remoteEventScope() {
    return g_scope;
}

RemoteEventGuard::RemoteEventGuard(InputOrigin origin, QString device, uint64_t timeMs)
    : previous_(g_scope) {
    g_scope.active = true;
    g_scope.origin = origin;
    g_scope.device = std::move(device);
    g_scope.timeMs = timeMs;
}

RemoteEventGuard::~RemoteEventGuard() {
    g_scope = previous_;
}

} // namespace cpap
