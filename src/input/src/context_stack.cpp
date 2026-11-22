// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/input/context_stack.h"

#include <algorithm>

namespace cpap {

ContextStack::ContextStack() {
    reset();
}

void ContextStack::reset() {
    stack_.clear();
    stack_.push_back(ContextId::Global);
}

void ContextStack::push(ContextId id) {
    if (id == ContextId::Global) return;
    if (contains(id)) return;
    stack_.push_back(id);
}

void ContextStack::pop(ContextId id) {
    if (id == ContextId::Global) return;
    auto it = std::find(stack_.rbegin(), stack_.rend(), id);
    if (it != stack_.rend()) {
        stack_.erase(std::next(it).base());
    }
}

bool ContextStack::contains(ContextId id) const {
    return std::find(stack_.begin(), stack_.end(), id) != stack_.end();
}

ContextId ContextStack::top() const {
    return stack_.empty() ? ContextId::Global : stack_.back();
}

std::vector<ContextId> ContextStack::order() const {
    std::vector<ContextId> result(stack_.rbegin(), stack_.rend());
    return result;
}

bool ContextStack::topSwallowsKeys() const {
    return top() == ContextId::TextInput;
}

bool isTextInputWhitelisted(Key key) {
    switch (key) {
    case Key::Escape:
    case Key::Back:
    case Key::Enter:
    case Key::Tab:
        return true;
    default:
        return false;
    }
}

} // namespace cpap
