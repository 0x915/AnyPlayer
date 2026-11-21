// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "cpap/input/action.h"
#include "cpap/input/input_event.h"

#include <array>
#include <optional>
#include <vector>

namespace cpap {

/// 上下文栈。栈顶优先；TextInput 独占键盘（白名单 Escape/Enter/Tab）。
class ContextStack {
public:
    ContextStack();

    void reset();
    void push(ContextId id);
    void pop(ContextId id);
    bool contains(ContextId id) const;
    ContextId top() const;

    /// 从栈顶到栈底的顺序。
    std::vector<ContextId> order() const;

    bool topSwallowsKeys() const;

private:
    std::vector<ContextId> stack_;
};

bool isTextInputWhitelisted(Key key);

} // namespace cpap
