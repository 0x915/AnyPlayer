# 03 · 输入适配层

> 适配层是**唯一**允许出现平台差异的地方。
> 它的职责：把各平台/各框架的原始事件，翻译成 [02](02-interaction-model.md) 定义的 `InputEvent`。
> 它的契约：**能拿到的全拿到，拿不到的上报为缺口。**

## 1. 适配器清单

| 适配器 | 目录 | 覆盖 | 平台 |
|---|---|---|---|
| `QtInputAdapter` | `src/input/qt/` | 键盘、鼠标、触摸、笔、滚轮、原生手势 | 全平台 |
| `Sdl3GamepadSource` | `src/input/sdl3/` | 手柄 | Windows / Linux |
| `AndroidGamepadSource` | `src/input/android/` | 手柄 | Android |

> **为什么手柄有两个实现**：SDL3 在 Android 上依赖 `SDLActivity` 注入输入事件，无法嵌入 Qt 的 Activity；因此 Android 直接读 `InputDevice` / `MotionEvent`。
> 这不违反架构：**契约不变，适配器可分叉**。

## 2. Qt 输入适配

作为 QML 窗口的事件过滤器（`QQuickWindow::installEventFilter`）或自定义 `QQuickItem` 的子类处理。

### 2.1 键盘

| Qt | `InputEvent` | 说明 |
|---|---|---|
| `QKeyEvent::key()` | `key` | 用映射表转成 `cpap::Key`；未知键直接丢弃 |
| `QKeyEvent::nativeScanCode()` | `scanCode` | Windows=扫描码；X11=keycode；Wayland=evdev；Android 硬件键盘=keycode，软键盘=0 |
| `QKeyEvent::modifiers()` | `mods` | 含 `Qt::MetaModifier` |
| `QKeyEvent::isAutoRepeat()` | `repeat` | |
| `QEvent::ShortcutOverride` | — | 焦点在 `TextField` 时必须放行，让 IME 处理 |

**AltGr**：Windows 上表现为 `Ctrl+Alt`，X11 上为 `Qt::GroupSwitchModifier`。
适配器统一归一化为 `Modifiers::AltGr`，并**在匹配绑定时优先于 Ctrl+Alt**（见 [05](05-actions-and-bindings.md) §4.3）。

**物理键与逻辑键**：

| 用途 | 用哪个 | 理由 |
|---|---|---|
| 快捷键（Ctrl+O） | `key`（逻辑） | 跟随用户布局 |
| WASD 类操作 | `scanCode`（物理） | 跟随物理位置 |

### 2.2 鼠标

| Qt | `InputEvent` |
|---|---|
| `QMouseEvent::position()` | `x, y`（窗口坐标，逻辑像素） |
| `QMouseEvent::button()` | `button`：Left→Primary, Right→Secondary, Middle→Tertiary, XButton1→Back, XButton2→Forward |
| `QEvent::HoverMove` / `HoverEnter` | `phase = Hover` |
| `QEvent::Leave` | `phase = Cancel` |

**要求：** 主窗口必须开启 hover 跟踪，否则 `Hover` 事件不产生（QML 侧由 `HoverHandler` 自动处理）。

### 2.3 滚轮

| Qt | 归一化 |
|---|---|
| `pixelDelta()` 非空 | `scrollY = pixelDelta.y() / 40.0`（40px 约等于 1 行） |
| `angleDelta()` | `scrollY = angleDelta.y() / 120.0` |
| `angleDelta().x()` | `scrollX = angleDelta.x() / 120.0`（横向滚轮 / Shift+滚轮） |

**禁止**用整数 notch 判定“翻页”，否则 Linux 平滑滚动会跳变。

### 2.4 触摸

| Qt | `InputEvent` |
|---|---|
| `QTouchEvent::points()` | 每个 `QEventPoint` 产生一条独立 `InputEvent`（含 `pointerId = point.id()`） |
| `QEventPoint::position()` | `x, y` |
| `QEventPoint::pressure()` | `pressure` |
| `QEventPoint::state()` | Pressed→`Press`，Updated→`Move`，Released→`Release` |
| `QEvent::TouchCancel` | `phase = Cancel`（**必须处理**） |

**已知限制：** Qt 不提供历史采样点（`getHistoricalXxx` 等价物）。快速滑动时手势层需要做插值平滑，误差 ≤ 1 帧。记录在 [13](13-design-review.md)。

### 2.5 笔

`QTabletEvent`：`pressure()`、`xTilt()/yTilt()`、`pointerType()`（Pen/Eraser）。
v0.1 只把笔当作带压力的 `DeviceClass::Pen`，不做倾斜笔画。

### 2.6 手势

| 来源 | 处理 |
|---|---|
| Qt `QNativeGestureEvent`（触控板捏合/旋转） | 直接转成 `Gesture::Pinch`，`scale` 取 `value()` |
| 触摸多点序列 | 由 `GestureRecognizer`（[02](02-interaction-model.md) §3）识别 |
| Windows press-and-hold | 系统可能已合成为右键：本层仍按 500ms 合成，并在 250ms 内对同位置 `Secondary` 去重 |

### 2.7 拖放

`QDragEnterEvent` / `QDropEvent` 中的本地文件路径 → `openRequested(QUrl)`。
不进入 `InputRouter`（拖放是文件语义，不是指针语义）。

## 3. 手柄适配

### 3.1 统一契约

```cpp
enum class GamepadButton {
    South, East, West, North,          // A/B/X/Y 或 ✕/○/□/△
    LeftBumper, RightBumper,
    LeftTrigger, RightTrigger,         // > 0.5 视为按下
    Back, Start, Guide,
    LeftStick, RightStick,
    DpadUp, DpadDown, DpadLeft, DpadRight
};

enum class GamepadAxis { LeftX, LeftY, RightX, RightY };

struct GamepadEvent {
    int           deviceId;
    GamepadType   type;        // Xbox / PlayStation / Nintendo / Generic
    GamepadButton button;      // 或
    GamepadAxis   axis; float value;
    bool          pressed;
    uint64_t      timeMs;
};
```

`GamepadType` 用于**按键标签**：UI 显示 `A/B/X/Y` 还是 `✕/○/□/△`。这是 `DeviceProfile` 的一部分。

### 3.2 SDL3（Windows / Linux）

```cpp
SDL_InitSubSystem(SDL_INIT_GAMEPAD);
SDL_SetGamepadEventsEnabled(true);

// 每帧（或 8ms 定时器）在主线程轮询
while (SDL_PollEvent(&e)) {
    switch (e.type) {
    case SDL_EVENT_GAMEPAD_ADDED:   /* SDL_OpenGamepad(e.gdevice.which) */ break;
    case SDL_EVENT_GAMEPAD_REMOVED: /* SDL_CloseGamepad */ break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: /* 映射到 GamepadButton */ break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: /* 死区 0.15，映射到 GamepadAxis */ break;
    }
}
```

| 要求 | 说明 |
|---|---|
| 死区 | 摇杆 0.15，扳机 0.10 |
| 去抖 | 同一按钮 16ms 内重复事件丢弃 |
| 类型识别 | `SDL_GetGamepadType()` → `GamepadType` |
| 热插拔 | `ADDED` / `REMOVED` 事件，更新 `DeviceProfile` |
| 震动 | `SDL_RumbleGamepad()`，仅在有震动能力时调用 |
| 线程 | 只在主线程 `SDL_PollEvent` |

### 3.3 Android 原生（Android 专用）

读取 `Activity.dispatchGenericMotionEvent` / `dispatchKeyEvent`：

| Android | `GamepadButton` |
|---|---|
| `KEYCODE_BUTTON_A` | South |
| `KEYCODE_BUTTON_B` | East |
| `KEYCODE_BUTTON_X` | West |
| `KEYCODE_BUTTON_Y` | North |
| `KEYCODE_BUTTON_L1/R1` | LeftBumper/RightBumper |
| `KEYCODE_BUTTON_L2/R2` 或 `AXIS_LTRIGGER/RT` | LeftTrigger/RightTrigger |
| `KEYCODE_BUTTON_START/SELECT/MODE` | Start/Back/Guide |
| `AXIS_HAT_X/Y` | Dpad |

必须在 `onGenericMotionEvent` 中返回 `true` 才能持续收到摇杆事件。

## 4. 平台投递矩阵（能力参考，不是决策依据）

> 这张表用于**适配器实现**和**排障**，不用于 UI 分支。

| 输入 | Windows | Linux X11 | Linux Wayland | Android（硬件键） |
|---|---|---|---|---|
| `Alt+F4` | `WM_SYSKEYDOWN`，应用可拦 | `XGrabKey`（焦点内） | 焦点内可达，合成器可能先吃 | `KEYCODE_F4 + META_ALT`，可达 |
| `Meta/Win` | 普通循环被 shell 吞；Raw Input 可拿 | `XGrabKey` 可拿 | 焦点内可达 | `KEYCODE_META_LEFT` 可达 |
| 鼠标中键/侧键 | `WM_MBUTTON` / `WM_XBUTTON` | `BTN_MIDDLE/SIDE/EXTRA` | 同 X11 | `BUTTON_TERTIARY/BACK/FORWARD` |
| 横向滚轮 | `WM_MOUSEHWHEEL` | hscroll axis | `axis_value120` | `AXIS_HSCROLL` |
| 触摸 | `WM_POINTER` | XI2 touch | `wl_touch` | `MotionEvent` |
| 长按→右键 | 系统合成（需关闭） | 自行合成 | 自行合成 | 自行合成 |
| Home / Recents | — | — | — | **系统保留，不可达** |
| 手柄 | XInput/HID | evdev | evdev | `InputDevice` |

**B 类缺口（系统保留）** 通过 `DeviceProfile::undeliverable` 上报，只影响提示文案与备用绑定，不影响功能定义。

## 5. 平台差异收敛点

| 差异 | 收敛位置 | 业务代码是否可见 |
|---|---|---|
| 键值/扫描码 | `QtInputAdapter::toKey()` | 否 |
| 滚轮单位 | `QtInputAdapter::normalizeWheel()` | 否 |
| 触摸点状态 | `QtInputAdapter::translateTouch()` | 否 |
| 长按阈值 | `GestureRecognizer`（共享） | 否 |
| 手柄布局 | `Sdl3GamepadSource` / `AndroidGamepadSource` | 否 |
| 设备热插拔 | `DeviceMonitor` | 否 |
| 系统手势拦截（v1.0 可选） | `src/platform/windows`（`SetGestureConfig`） | 否 |
| 系统保留键 | `DeviceProfile::undeliverable` | 仅提示 |

## 6. 测试要求

| 用例 | 期望 |
|---|---|
| 按下 Ctrl+O | 产生 `Key::O` + `Ctrl`，匹配 `App.Open` |
| 按下 AltGr+Q（德语布局） | `mods = AltGr`，不误匹配 Ctrl+Alt |
| 滚轮 120 单位 | `scrollY == 1.0` |
| 触摸按下后系统取消 | `phase == Cancel`，所有手势状态复位 |
| 长按 500ms 不动 | 恰好产生一个 `Secondary` |
| 长按期间移动 20dp | 不产生 `Secondary`，产生 `Pan` |
| 手柄热插拔 | 5 帧内 `DeviceProfile.hasGamepad` 更新 |
| 同时两个触摸点 | 两条事件，`pointerId` 不同 |
