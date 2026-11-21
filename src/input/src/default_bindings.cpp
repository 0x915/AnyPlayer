// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/input/action.h"
#include "cpap/input/action_map.h"

namespace cpap {

namespace {

Binding key(ContextId ctx, Key k, Modifiers mods, ActionId a) {
    (void)ctx;
    return Binding{KeyTrigger{k, mods, 0}, a};
}

Binding pointer(ContextId ctx, PointerButton b, uint8_t taps, ActionId a) {
    (void)ctx;
    return Binding{PointerTrigger{b, taps}, a};
}

Binding wheel(ContextId ctx, int dir, ActionId a) {
    (void)ctx;
    return Binding{WheelTrigger{dir}, a};
}

Binding pad(ContextId ctx, GamepadButton b, ActionId a) {
    (void)ctx;
    return Binding{GamepadTrigger{b}, a};
}

void addGlobal(ActionMap& m) {
    m.add(ContextId::Global, key(ContextId::Global, Key::O, mod::Ctrl, ActionId::AppOpen));
    m.add(ContextId::Global, key(ContextId::Global, Key::Comma, mod::Ctrl, ActionId::AppSettings));
    m.add(ContextId::Global, key(ContextId::Global, Key::F1, mod::None, ActionId::AppAbout));
    m.add(ContextId::Global, key(ContextId::Global, Key::Q, mod::Ctrl, ActionId::AppQuit));
    m.add(ContextId::Global, key(ContextId::Global, Key::F4, mod::Alt, ActionId::AppQuit));
    m.add(ContextId::Global, key(ContextId::Global, Key::Escape, mod::None, ActionId::UiBack));
    m.add(ContextId::Global, key(ContextId::Global, Key::F11, mod::None, ActionId::AppFullscreen));
    m.add(ContextId::Global, key(ContextId::Global, Key::Enter, mod::Alt, ActionId::AppFullscreen));
    m.add(ContextId::Global, key(ContextId::Global, Key::MediaPlayPause, mod::None, ActionId::PlaybackToggle));
    m.add(ContextId::Global, key(ContextId::Global, Key::MediaStop, mod::None, ActionId::PlaybackStop));
    m.add(ContextId::Global, key(ContextId::Global, Key::VolumeUp, mod::None, ActionId::PlaybackVolumeUp));
    m.add(ContextId::Global, key(ContextId::Global, Key::VolumeDown, mod::None, ActionId::PlaybackVolumeDown));
    m.add(ContextId::Global, key(ContextId::Global, Key::VolumeMute, mod::None, ActionId::PlaybackMute));
}

void addPlayer(ActionMap& m) {
    constexpr auto P = ContextId::Player;
    m.add(P, key(P, Key::Space, mod::None, ActionId::PlaybackToggle));
    m.add(P, key(P, Key::K, mod::None, ActionId::PlaybackToggle));
    m.add(P, key(P, Key::Left, mod::None, ActionId::PlaybackSeekBackSmall));
    m.add(P, key(P, Key::Right, mod::None, ActionId::PlaybackSeekFwdSmall));
    m.add(P, key(P, Key::Left, mod::Ctrl, ActionId::PlaybackSeekBackLarge));
    m.add(P, key(P, Key::Right, mod::Ctrl, ActionId::PlaybackSeekFwdLarge));
    m.add(P, key(P, Key::Up, mod::None, ActionId::PlaybackVolumeUp));
    m.add(P, key(P, Key::Down, mod::None, ActionId::PlaybackVolumeDown));
    m.add(P, key(P, Key::M, mod::None, ActionId::PlaybackMute));
    m.add(P, key(P, Key::LeftBracket, mod::None, ActionId::PlaybackSpeedDown));
    m.add(P, key(P, Key::RightBracket, mod::None, ActionId::PlaybackSpeedUp));
    m.add(P, key(P, Key::F, mod::None, ActionId::AppFullscreen));
    m.add(P, key(P, Key::Escape, mod::None, ActionId::UiBack));
    m.add(P, key(P, Key::F10, mod::Shift, ActionId::UiContextMenu));
    m.add(P, key(P, Key::C, mod::None, ActionId::TrackToggleSubtitle));
    m.add(P, key(P, Key::V, mod::None, ActionId::TrackNextSubtitle));
    m.add(P, key(P, Key::B, mod::None, ActionId::TrackNextAudio));

    m.add(P, pointer(P, PointerButton::Secondary, 1, ActionId::UiContextMenu));
    m.add(P, pointer(P, PointerButton::Primary, 1, ActionId::PlaybackToggle));
    m.add(P, pointer(P, PointerButton::Primary, 2, ActionId::AppFullscreen));
    m.add(P, wheel(P, +1, ActionId::PlaybackVolumeUp));
    m.add(P, wheel(P, -1, ActionId::PlaybackVolumeDown));
}

void addPlayerControlsHidden(ActionMap& m) {
    constexpr auto C = ContextId::PlayerControlsHidden;
    m.add(C, pad(C, GamepadButton::South, ActionId::PlaybackToggle));
    m.add(C, pad(C, GamepadButton::East, ActionId::UiBack));
    m.add(C, pad(C, GamepadButton::West, ActionId::UiToggleControls));
    m.add(C, pad(C, GamepadButton::North, ActionId::UiContextMenu));
    m.add(C, pad(C, GamepadButton::Start, ActionId::PlaybackToggle));
    m.add(C, pad(C, GamepadButton::Back, ActionId::UiBack));
    m.add(C, pad(C, GamepadButton::LeftBumper, ActionId::PlaybackSeekBackLarge));
    m.add(C, pad(C, GamepadButton::RightBumper, ActionId::PlaybackSeekFwdLarge));
    m.add(C, pad(C, GamepadButton::DpadLeft, ActionId::PlaybackSeekBackSmall));
    m.add(C, pad(C, GamepadButton::DpadRight, ActionId::PlaybackSeekFwdSmall));
    m.add(C, pad(C, GamepadButton::DpadUp, ActionId::PlaybackVolumeUp));
    m.add(C, pad(C, GamepadButton::DpadDown, ActionId::PlaybackVolumeDown));
}

void addPlayerControlsVisible(ActionMap& m) {
    constexpr auto C = ContextId::PlayerControlsVisible;
    // 控制条可见时：方向键与确认键用于焦点导航，而不是播放控制
    m.add(C, key(C, Key::Left, mod::None, ActionId::UiFocusPrev));
    m.add(C, key(C, Key::Right, mod::None, ActionId::UiFocusNext));
    m.add(C, key(C, Key::Up, mod::None, ActionId::UiFocusUp));
    m.add(C, key(C, Key::Down, mod::None, ActionId::UiFocusDown));
    m.add(C, key(C, Key::Space, mod::None, ActionId::UiConfirm));
    m.add(C, key(C, Key::Enter, mod::None, ActionId::UiConfirm));

    m.add(C, pad(C, GamepadButton::South, ActionId::UiConfirm));
    m.add(C, pad(C, GamepadButton::East, ActionId::UiBack));
    m.add(C, pad(C, GamepadButton::West, ActionId::UiToggleControls));
    m.add(C, pad(C, GamepadButton::North, ActionId::UiContextMenu));
    m.add(C, pad(C, GamepadButton::Start, ActionId::PlaybackToggle));
    m.add(C, pad(C, GamepadButton::DpadLeft, ActionId::UiFocusPrev));
    m.add(C, pad(C, GamepadButton::DpadRight, ActionId::UiFocusNext));
    m.add(C, pad(C, GamepadButton::DpadUp, ActionId::UiFocusUp));
    m.add(C, pad(C, GamepadButton::DpadDown, ActionId::UiFocusDown));
    m.add(C, pad(C, GamepadButton::LeftBumper, ActionId::PlaybackSeekBackLarge));
    m.add(C, pad(C, GamepadButton::RightBumper, ActionId::PlaybackSeekFwdLarge));
}

void addDialog(ActionMap& m) {
    constexpr auto C = ContextId::Dialog;
    m.add(C, key(C, Key::Escape, mod::None, ActionId::UiBack));
    m.add(C, key(C, Key::Enter, mod::None, ActionId::UiConfirm));
    m.add(C, key(C, Key::Tab, mod::None, ActionId::UiFocusNext));
    m.add(C, key(C, Key::Tab, mod::Shift, ActionId::UiFocusPrev));
    m.add(C, pad(C, GamepadButton::South, ActionId::UiConfirm));
    m.add(C, pad(C, GamepadButton::East, ActionId::UiBack));
}

} // namespace

ActionMap ActionMap::createDefault() {
    ActionMap map;
    addGlobal(map);
    addPlayer(map);
    addPlayerControlsHidden(map);
    addPlayerControlsVisible(map);
    addDialog(map);
    return map;
}

const char* toString(ActionId id) {
    switch (id) {
    case ActionId::None:                   return "None";
    case ActionId::AppOpen:                return "App.Open";
    case ActionId::AppQuit:                return "App.Quit";
    case ActionId::AppSettings:            return "App.Settings";
    case ActionId::AppAbout:               return "App.About";
    case ActionId::AppFullscreen:          return "App.Fullscreen";
    case ActionId::PlaybackToggle:         return "Playback.Toggle";
    case ActionId::PlaybackStop:           return "Playback.Stop";
    case ActionId::PlaybackSeekBackSmall:  return "Playback.SeekBackSmall";
    case ActionId::PlaybackSeekFwdSmall:   return "Playback.SeekFwdSmall";
    case ActionId::PlaybackSeekBackLarge:  return "Playback.SeekBackLarge";
    case ActionId::PlaybackSeekFwdLarge:   return "Playback.SeekFwdLarge";
    case ActionId::PlaybackVolumeUp:       return "Playback.VolumeUp";
    case ActionId::PlaybackVolumeDown:     return "Playback.VolumeDown";
    case ActionId::PlaybackMute:           return "Playback.Mute";
    case ActionId::PlaybackSpeedUp:        return "Playback.SpeedUp";
    case ActionId::PlaybackSpeedDown:      return "Playback.SpeedDown";
    case ActionId::TrackNextAudio:         return "Track.NextAudio";
    case ActionId::TrackNextSubtitle:      return "Track.NextSubtitle";
    case ActionId::TrackToggleSubtitle:    return "Track.ToggleSubtitle";
    case ActionId::UiBack:                 return "Ui.Back";
    case ActionId::UiConfirm:              return "Ui.Confirm";
    case ActionId::UiToggleControls:       return "Ui.ToggleControls";
    case ActionId::UiContextMenu:          return "Ui.ContextMenu";
    case ActionId::UiFocusNext:            return "Ui.FocusNext";
    case ActionId::UiFocusPrev:            return "Ui.FocusPrev";
    case ActionId::UiFocusUp:              return "Ui.FocusUp";
    case ActionId::UiFocusDown:            return "Ui.FocusDown";
    }
    return "Unknown";
}

const char* toString(ContextId id) {
    switch (id) {
    case ContextId::Global:                return "Global";
    case ContextId::Player:                return "Player";
    case ContextId::PlayerControlsHidden:  return "PlayerControlsHidden";
    case ContextId::PlayerControlsVisible: return "PlayerControlsVisible";
    case ContextId::Dialog:                return "Dialog";
    case ContextId::TextInput:             return "TextInput";
    }
    return "Unknown";
}

} // namespace cpap
