// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/input/action_map.h"

namespace cpap {

namespace {

constexpr uint32_t kImportant = mod::Ctrl | mod::Alt | mod::Meta;

bool modifiersMatch(Modifiers triggerMods, Modifiers eventMods) {
    if (triggerMods & mod::AltGr) {
        return (eventMods & mod::AltGr) != 0;
    }
    if (eventMods & mod::AltGr) {
        return false; // AltGr 不是 Ctrl+Alt
    }
    if ((triggerMods & kImportant) != 0) {
        return (eventMods & kImportant) == (triggerMods & kImportant)
            && (eventMods & mod::Shift) == (triggerMods & mod::Shift);
    }
    return (eventMods & kImportant) == 0; // 无修饰键：忽略 Shift
}

} // namespace

void ActionMap::add(ContextId context, Binding binding) {
    bindings_.emplace_back(context, std::move(binding));
}

bool ActionMap::matches(const Trigger& trigger, const InputEvent& event) {
    return std::visit(
        [&event](const auto& t) -> bool {
            using T = std::decay_t<decltype(t)>;
            if constexpr (std::is_same_v<T, KeyTrigger>) {
                if (event.device != DeviceClass::Keyboard) return false;
                if (event.phase != InputPhase::Press) return false;
                if (t.scanCode != 0) {
                    return event.scanCode != 0 && t.scanCode == event.scanCode
                        && modifiersMatch(t.mods, event.mods);
                }
                return t.key == event.key && modifiersMatch(t.mods, event.mods);
            } else if constexpr (std::is_same_v<T, PointerTrigger>) {
                if (event.device == DeviceClass::Keyboard || event.device == DeviceClass::Gamepad)
                    return false;
                if (event.phase != InputPhase::Press) return false;
                return event.button == t.button && event.tapCount == t.tapCount;
            } else if constexpr (std::is_same_v<T, WheelTrigger>) {
                if (event.phase != InputPhase::Scroll) return false;
                if (t.direction > 0) return event.scrollY >= 0.5f || event.scrollX <= -0.5f;
                return event.scrollY <= -0.5f || event.scrollX >= 0.5f;
            } else {
                if (event.device != DeviceClass::Gamepad) return false;
                if (event.phase != InputPhase::Press) return false;
                return event.gamepadButton == t.button;
            }
        },
        trigger);
}

std::optional<ActionId> ActionMap::match(const InputEvent& event, const ContextStack& stack) const {
    // 文本输入独占：由 InputRouter 决定消费/放行，这里不匹配任何全局动作。
    if (stack.topSwallowsKeys() && event.device == DeviceClass::Keyboard) {
        return std::nullopt;
    }

    for (ContextId ctx : stack.order()) {
        for (const auto& [bindingCtx, binding] : bindings_) {
            if (bindingCtx != ctx) continue;
            if (matches(binding.trigger, event)) {
                return binding.action;
            }
        }
    }
    return std::nullopt;
}

bool ActionMap::hasConflict(ContextId context, const Trigger& trigger, ActionId ignore) const {
    for (const auto& [bindingCtx, binding] : bindings_) {
        if (bindingCtx != context) continue;
        if (binding.action == ignore) continue;
        if (binding.trigger.index() != trigger.index()) continue;
        // 简化：同类型同参数视为冲突（见 doc/05 §8）
        const bool same = std::visit(
            [&trigger](const auto& a) -> bool {
                using T = std::decay_t<decltype(a)>;
                const auto* b = std::get_if<T>(&trigger);
                if (!b) return false;
                if constexpr (std::is_same_v<T, KeyTrigger>) {
                    return a.key == b->key && a.mods == b->mods && a.scanCode == b->scanCode;
                } else if constexpr (std::is_same_v<T, PointerTrigger>) {
                    return a.button == b->button && a.tapCount == b->tapCount;
                } else if constexpr (std::is_same_v<T, WheelTrigger>) {
                    return a.direction == b->direction;
                } else {
                    return a.button == b->button;
                }
            },
            trigger);
        if (same) return true;
    }
    return false;
}

} // namespace cpap
