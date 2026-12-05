// SPDX-License-Identifier: LGPL-2.1-or-later
// 输入契约的单元测试（无 Qt 依赖）。
#include "cpap/core/player_status.h"
#include "cpap/input/action_map.h"
#include "cpap/input/context_stack.h"
#include "cpap/input/gesture_recognizer.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int g_failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_failures;                                                        \
        }                                                                        \
    } while (0)

using namespace cpap;

InputEvent keyEvent(Key key, Modifiers mods = mod::None) {
    InputEvent e;
    e.device = DeviceClass::Keyboard;
    e.phase = InputPhase::Press;
    e.key = key;
    e.mods = mods;
    return e;
}

InputEvent padEvent(GamepadButton button) {
    InputEvent e;
    e.device = DeviceClass::Gamepad;
    e.phase = InputPhase::Press;
    e.gamepadButton = button;
    return e;
}

void testKeyBindings() {
    const ActionMap map = ActionMap::createDefault();
    ContextStack ctx;

    CHECK(map.match(keyEvent(Key::O, mod::Ctrl), ctx) == ActionId::AppOpen);
    CHECK(map.match(keyEvent(Key::O, mod::Ctrl | mod::Shift), ctx) == std::nullopt);
    CHECK(map.match(keyEvent(Key::Q, mod::Ctrl), ctx) == ActionId::AppQuit);
    CHECK(map.match(keyEvent(Key::F11), ctx) == ActionId::AppFullscreen);
    CHECK(map.match(keyEvent(Key::O), ctx) == std::nullopt);
}

void testAltGr() {
    ActionMap map;
    map.add(ContextId::Global, Binding{KeyTrigger{Key::Q, mod::Ctrl | mod::Alt, 0}, ActionId::AppOpen});
    map.add(ContextId::Global, Binding{KeyTrigger{Key::Q, mod::AltGr, 0}, ActionId::AppSettings});

    ContextStack ctx;
    CHECK(map.match(keyEvent(Key::Q, mod::AltGr), ctx) == ActionId::AppSettings);
    CHECK(map.match(keyEvent(Key::Q, mod::Ctrl | mod::Alt), ctx) == ActionId::AppOpen);
}

void testTextInputSwallow() {
    ActionMap map = ActionMap::createDefault();
    ContextStack ctx;
    ctx.push(ContextId::Player);
    ctx.push(ContextId::TextInput);

    // TextInput 顶层时不匹配任何全局动作，由 InputRouter 决定消费
    CHECK(map.match(keyEvent(Key::Space), ctx) == std::nullopt);
    CHECK(isTextInputWhitelisted(Key::Escape));
    CHECK(isTextInputWhitelisted(Key::Enter));
    CHECK(isTextInputWhitelisted(Key::Tab));
    CHECK(!isTextInputWhitelisted(Key::Space));

    ctx.pop(ContextId::TextInput);
    CHECK(map.match(keyEvent(Key::Space), ctx) == ActionId::PlaybackToggle);
}

void testContextPriority() {
    ActionMap map = ActionMap::createDefault();
    ContextStack ctx;
    ctx.push(ContextId::Player);
    ctx.push(ContextId::PlayerControlsVisible);

    // 控制条可见时：South = UiConfirm
    CHECK(map.match(padEvent(GamepadButton::South), ctx) == ActionId::UiConfirm);
    // 控制条可见时：方向键是焦点导航，不是 seek
    CHECK(map.match(keyEvent(Key::Left), ctx) == ActionId::UiFocusPrev);
    CHECK(map.match(keyEvent(Key::Space), ctx) == ActionId::UiConfirm);

    ctx.pop(ContextId::PlayerControlsVisible);
    ctx.push(ContextId::PlayerControlsHidden);
    CHECK(map.match(padEvent(GamepadButton::South), ctx) == ActionId::PlaybackToggle);
    // 控制条隐藏时：方向键是 seek
    CHECK(map.match(keyEvent(Key::Left), ctx) == ActionId::PlaybackSeekBackSmall);
    CHECK(map.match(keyEvent(Key::Space), ctx) == ActionId::PlaybackToggle);
}

void testGlobalEscape() {
    const ActionMap map = ActionMap::createDefault();
    ContextStack ctx;
    CHECK(map.match(keyEvent(Key::Escape), ctx) == ActionId::UiBack);
}

void testPlayerKeys() {
    ActionMap map = ActionMap::createDefault();
    ContextStack ctx;
    ctx.push(ContextId::Player);

    CHECK(map.match(keyEvent(Key::Space), ctx) == ActionId::PlaybackToggle);
    CHECK(map.match(keyEvent(Key::Left), ctx) == ActionId::PlaybackSeekBackSmall);
    CHECK(map.match(keyEvent(Key::Right, mod::Ctrl), ctx) == ActionId::PlaybackSeekFwdLarge);
    CHECK(map.match(keyEvent(Key::Escape), ctx) == ActionId::UiBack);

    InputEvent pad;
    pad.device = DeviceClass::Gamepad;
    pad.phase = InputPhase::Press;
    pad.gamepadButton = GamepadButton::South;
    ctx.push(ContextId::PlayerControlsHidden);
    CHECK(map.match(pad, ctx) == ActionId::PlaybackToggle);
}

void testLongPressSynthesis() {
    std::vector<InputEvent> emitted;
    GestureRecognizer recognizer;
    recognizer.setEmit([&](const InputEvent& e) { emitted.push_back(e); });

    InputEvent press;
    press.device = DeviceClass::Touch;
    press.phase = InputPhase::Press;
    press.pointerId = 1;
    press.x = 100;
    press.y = 100;
    press.timeMs = 1000;
    recognizer.feed(press);

    recognizer.poll(1200);
    CHECK(emitted.empty());

    recognizer.poll(1500);
    CHECK(emitted.size() == 1);
    CHECK(!emitted.empty() && emitted.back().button == PointerButton::Secondary);

    // 去重：250ms 内重复触发只产生一次
    recognizer.poll(1600);
    CHECK(emitted.size() == 1);
}

void testLongPressCancelledByMove() {
    std::vector<InputEvent> emitted;
    GestureRecognizer recognizer;
    recognizer.setEmit([&](const InputEvent& e) { emitted.push_back(e); });

    InputEvent press;
    press.device = DeviceClass::Touch;
    press.phase = InputPhase::Press;
    press.pointerId = 1;
    press.x = 10;
    press.y = 10;
    press.timeMs = 0;
    recognizer.feed(press);

    InputEvent move = press;
    move.phase = InputPhase::Move;
    move.x = 40;
    move.y = 10;
    move.timeMs = 100;
    recognizer.feed(move);

    recognizer.poll(600);
    CHECK(emitted.empty());
}

void testDoubleTap() {
    std::vector<InputEvent> emitted;
    GestureRecognizer recognizer;
    recognizer.setEmit([&](const InputEvent& e) { emitted.push_back(e); });

    auto tap = [&](uint64_t t) {
        InputEvent press;
        press.device = DeviceClass::Touch;
        press.phase = InputPhase::Press;
        press.pointerId = 1;
        press.x = 50;
        press.y = 50;
        press.timeMs = t;
        recognizer.feed(press);

        InputEvent release = press;
        release.phase = InputPhase::Release;
        release.timeMs = t + 50;
        recognizer.feed(release);
    };

    tap(1000);
    tap(1200);

    CHECK(emitted.size() == 1);
    if (!emitted.empty()) {
        CHECK(emitted[0].tapCount == 2);
    }
}

void testSingleTapDelayed() {
    std::vector<InputEvent> emitted;
    GestureRecognizer recognizer;
    recognizer.setMouseDoubleClickMs(300);
    recognizer.setEmit([&](const InputEvent& e) { emitted.push_back(e); });

    InputEvent press;
    press.device = DeviceClass::Mouse;
    press.phase = InputPhase::Press;
    press.button = PointerButton::Primary;
    press.x = 20;
    press.y = 20;
    press.timeMs = 1000;
    recognizer.feed(press);

    InputEvent release = press;
    release.phase = InputPhase::Release;
    release.timeMs = 1050;
    recognizer.feed(release);

    recognizer.poll(1100);
    CHECK(emitted.empty());

    recognizer.poll(1400);
    CHECK(emitted.size() == 1);
    if (!emitted.empty()) {
        CHECK(emitted[0].tapCount == 1);
        CHECK(emitted[0].button == PointerButton::Primary);
    }
}

void testMouseLongPressDoesNotOpenMenu() {
    std::vector<InputEvent> emitted;
    GestureRecognizer recognizer;
    recognizer.setEmit([&](const InputEvent& e) { emitted.push_back(e); });

    InputEvent press;
    press.device = DeviceClass::Mouse;
    press.phase = InputPhase::Press;
    press.button = PointerButton::Primary;
    press.x = 10;
    press.y = 10;
    press.timeMs = 0;
    recognizer.feed(press);

    recognizer.poll(700);
    CHECK(emitted.empty());
}

void testMouseDoubleClickWindow() {
    std::vector<InputEvent> emitted;
    GestureRecognizer recognizer;
    recognizer.setMouseDoubleClickMs(560);
    recognizer.setEmit([&](const InputEvent& e) { emitted.push_back(e); });

    auto tap = [&](uint64_t t) {
        InputEvent press;
        press.device = DeviceClass::Mouse;
        press.phase = InputPhase::Press;
        press.button = PointerButton::Primary;
        press.x = 30;
        press.y = 30;
        press.timeMs = t;
        recognizer.feed(press);
        InputEvent release = press;
        release.phase = InputPhase::Release;
        release.timeMs = t + 40;
        recognizer.feed(release);
    };

    tap(1000);
    recognizer.poll(1300);      // 560ms 窗口内，不应提前发出单击
    CHECK(emitted.empty());

    tap(1400);                  // 400ms 后：双击
    CHECK(emitted.size() == 1);
    if (!emitted.empty()) CHECK(emitted[0].tapCount == 2);
}

void testCancelPendingTap() {
    std::vector<InputEvent> emitted;
    GestureRecognizer recognizer;
    recognizer.setEmit([&](const InputEvent& e) { emitted.push_back(e); });

    InputEvent press;
    press.device = DeviceClass::Mouse;
    press.phase = InputPhase::Press;
    press.button = PointerButton::Primary;
    press.x = 5;
    press.y = 5;
    press.timeMs = 0;
    recognizer.feed(press);
    InputEvent release = press;
    release.phase = InputPhase::Release;
    release.timeMs = 30;
    recognizer.feed(release);

    recognizer.cancelPendingTap();
    recognizer.poll(2000);
    CHECK(emitted.empty());
}

void testFlushPendingTap() {
    std::vector<InputEvent> emitted;
    GestureRecognizer recognizer;
    recognizer.setEmit([&](const InputEvent& e) { emitted.push_back(e); });

    InputEvent press;
    press.device = DeviceClass::Touch;
    press.phase = InputPhase::Press;
    press.pointerId = 1;
    press.x = 10;
    press.y = 20;
    press.timeMs = 1000;
    recognizer.feed(press);
    InputEvent release = press;
    release.phase = InputPhase::Release;
    release.timeMs = 1040;
    recognizer.feed(release);

    CHECK(emitted.empty());
    recognizer.flushPendingTap();
    CHECK(emitted.size() == 1);
    if (emitted.size() == 1) {
        CHECK(emitted[0].tapCount == 1);
        CHECK(emitted[0].timeMs == 1040);
    }
}

void testClamps() {
    CHECK(clampPosition(-5, 1000) == 0);
    CHECK(clampPosition(1500, 1000) == 1000);
    CHECK(clampPosition(500, 0) == 500);
    CHECK(clampVolume(-1.0f) == 0.0f);
    CHECK(clampVolume(101.0f) == 100.0f);
    CHECK(clampSpeed(0.1) == 0.25);
    CHECK(clampSpeed(9.0) == 4.0);
}

void testStateEquality() {
    PlayerStatus a;
    PlayerStatus b;
    CHECK(a == b);
    b.positionMs = 10;
    CHECK(!(a == b));
}

} // namespace

int main() {
    testKeyBindings();
    testAltGr();
    testTextInputSwallow();
    testContextPriority();
    testGlobalEscape();
    testPlayerKeys();
    testLongPressSynthesis();
    testLongPressCancelledByMove();
    testDoubleTap();
    testSingleTapDelayed();
    testMouseLongPressDoesNotOpenMenu();
    testMouseDoubleClickWindow();
    testCancelPendingTap();
    testFlushPendingTap();
    testClamps();
    testStateEquality();

    if (g_failures == 0) {
        std::printf("All input/core tests passed.\n");
        return 0;
    }
    std::printf("%d test(s) failed.\n", g_failures);
    return 1;
}
