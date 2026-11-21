// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "cpap/input/action.h"
#include "cpap/input/context_stack.h"
#include "cpap/input/input_event.h"

#include <optional>
#include <utility>
#include <vector>

namespace cpap {

/// 动作表：Trigger -> Action。没有平台维度。
class ActionMap {
public:
    void add(ContextId context, Binding binding);

    /// 默认绑定（见 doc/05-actions-and-bindings.md）。
    static ActionMap createDefault();

    /// 按上下文栈从顶到底匹配，返回第一个命中的动作。
    std::optional<ActionId> match(const InputEvent& event, const ContextStack& stack) const;

    /// 指定上下文内是否已存在等价 Trigger（用于重绑定冲突检测）。
    bool hasConflict(ContextId context, const Trigger& trigger, ActionId ignore = ActionId::None) const;

    size_t size() const { return bindings_.size(); }

    static bool matches(const Trigger& trigger, const InputEvent& event);

private:
    std::vector<std::pair<ContextId, Binding>> bindings_;
};

} // namespace cpap
