// SPDX-License-Identifier: LGPL-2.1-or-later
// 意图（Action）与触发器（Trigger）。绑定表里没有平台列。
#pragma once

#include "cpap/input/input_event.h"

#include <cstdint>
#include <variant>

namespace cpap {

enum class ActionId {
    None = 0,
    // 应用
    AppOpen, AppOpenUrl, AppQuit, AppSettings, AppAbout, AppFullscreen,
    // 播放
    PlaybackToggle, PlaybackStop,
    PlaybackSeekBackSmall, PlaybackSeekFwdSmall,
    PlaybackSeekBackLarge, PlaybackSeekFwdLarge,
    PlaybackVolumeUp, PlaybackVolumeDown,
    PlaybackMute, PlaybackSpeedUp, PlaybackSpeedDown,
    // 轨道
    TrackNextAudio, TrackNextSubtitle, TrackToggleSubtitle,
    // 界面
    UiBack, UiConfirm, UiToggleControls, UiContextMenu,
    UiFocusNext, UiFocusPrev,
    UiFocusUp, UiFocusDown,
};

enum class ContextId {
    Global = 0,
    Player,
    PlayerControlsHidden,
    PlayerControlsVisible,
    Dialog,
    TextInput,
};

/// 逻辑键触发器。
struct KeyTrigger {
    Key key = Key::Unknown;
    Modifiers mods = mod::None;
    uint32_t scanCode = 0;   // 非 0 时按物理键匹配
};

/// 指针按键触发器；tapCount=2 表示双击。
struct PointerTrigger {
    PointerButton button = PointerButton::Primary;
    uint8_t tapCount = 1;
};

/// 滚轮触发器；direction = +1 向上/向左，-1 向下/向右。
struct WheelTrigger {
    int direction = 1;
};

/// 手柄按键触发器（含十字键）。
struct GamepadTrigger {
    GamepadButton button = GamepadButton::South;
};

using Trigger = std::variant<KeyTrigger, PointerTrigger, WheelTrigger, GamepadTrigger>;

struct Binding {
    Trigger trigger;
    ActionId action = ActionId::None;
};

const char* toString(ActionId id);
const char* toString(ContextId id);

} // namespace cpap
