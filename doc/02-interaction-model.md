# 02 · 交互模型

> 本文定义“UI 能看到的世界”。**这个世界里没有操作系统，只有设备。**

## 1. 第一原则

1. **输入能力属于设备，不属于平台。** 键盘插上就有，触屏有就有。GUI 不得因为“当前在 Android”而禁用 Alt+F4。
2. **业务代码只认设备类别（`DeviceClass`），不认来源平台。**
3. **框架负责把平台的原始事件变成归一化事件；业务代码看不到原始事件。**
4. **同一意图在所有设备上都有入口。** 缺的只是物理可达性，不是逻辑可用性。

## 2. 归一化事件

UI 与 InputRouter 之间只有这一种事件（定义见 `src/input/include/cpap/input/input_event.h`）：

```cpp
enum class DeviceClass { Keyboard, Mouse, Touch, Pen, Gamepad };

enum class InputPhase { Press, Release, Move, Hover, Cancel, Scroll };

enum class PointerButton { None, Primary, Secondary, Tertiary, Back, Forward };

enum class Key { Unknown, Escape, Enter, Space, Tab, Backspace, Delete,
                 Left, Right, Up, Down, Home, End, PageUp, PageDown,
                 F1 /* … F12 */, A /* … Z */, Digit0 /* … */,
                 MediaPlayPause, MediaNext, MediaPrev, MediaStop,
                 VolumeUp, VolumeDown, Mute, Menu };

struct InputEvent {
    DeviceClass   device;      // 设备类别，唯一合法的分类维度
    InputPhase    phase;
    int           pointerId;   // 触摸多点区分；鼠标恒为 0
    float         x, y;        // 窗口逻辑坐标（dp）
    PointerButton button;
    float         scrollX, scrollY;   // 归一化：120 单位 = 1.0 行
    Key           key;
    uint32_t      scanCode;    // 物理键（用于 WASD 类绑定），0 表示未知
    Modifiers     mods;        // Ctrl/Alt/Shift/Meta/AltGr
    bool          repeat;
    float         pressure;    // 0..1，无压力设备恒为 1
    uint64_t      timeMs;      // 单调时钟
};
```

**不允许出现在事件里的东西：** `platform`、`nativeKeyCode`、`HWND`、`jobject`、`wl_surface`。

### 2.1 设备能力（运行时探测）

```cpp
struct DeviceProfile {
    bool hasKeyboard  = false;
    bool hasPointer   = false;   // 鼠标/触控板：有 hover、有右键
    bool hasTouch     = false;
    bool hasPen       = false;
    bool hasGamepad   = false;
    int  maxTouchPoints = 0;
};
```

UI 用它决定 **提示什么、多大点击区域**，**不决定功能是否存在**。

| 用途 | 示例 |
|---|---|
| ✅ 允许 | `hasPointer ? 显示“右键菜单”提示 : 显示“长按”提示` |
| ✅ 允许 | `hasTouch ? 按钮最小 48dp : 按钮最小 32dp` |
| ❌ 禁止 | `hasTouch ? 禁用右键 : 启用右键` |

### 2.2 能力变化

插拔键盘/手柄会实时改变 `DeviceProfile`，UI 必须响应：

| 变化 | UI 行为 |
|---|---|
| 手柄接入 | 顶部提示“手柄已连接”，焦点环开始对 `DeviceClass::Gamepad` 可见 |
| 最后输入变为键盘/手柄 | 显示焦点环（`focusVisible = true`） |
| 最后输入变为触摸 | 隐藏焦点环，隐藏 hover 类提示 |
| 所有指针设备移除 | 不隐藏任何功能，只改变提示文案 |

### 2.3 组件级输入作用域（InputScope）

**默认规则：组件消费自己的输入，不向父级/窗口冒泡。**

```qml
InputScope {
    anchors.fill: parent
    scopeId: "video"
    capturesPointer: app.player.hasMedia
    capturesKeys: false
    propagateUnhandled: false          // 默认 false
    captureTriggers: []                // 空 = 全部；可只接管 ["WheelUp","Secondary"]
    bindings: [
        { trigger: "Primary",   action: "Playback.Toggle" },
        { trigger: "DoubleTap", action: "App.Fullscreen" },
        { trigger: "Secondary", action: "Ui.ContextMenu" },
        { trigger: "WheelUp",   action: "Playback.VolumeUp" }
    ]
    onTriggered: (action, trigger, pos) => app.triggerAction(action, pos)
}
```

| 作用域 | capturesPointer | capturesKeys | 默认绑定 |
|---|---|---|---|
| `video` | `hasMedia` | false | 单击 / 双击 / 右键 / 长按 / 滚轮 |
| `titlebar` | false | false | 槽位（拖动/双击由 QML 处理） |
| `toolbar` | false | false | 槽位（按钮自行处理） |
| `seekbar` | false | false | 槽位（滑块自行处理） |
| `sidepanel` | false | false | 槽位（内容自行处理） |
| 菜单 / 对话框 | 独立窗口 | — | 自身处理 |

规则：
1. 指针按下时取**场景坐标下最上层**的 `InputScope`；
2. `capturesPointer=true` → 该组件拥有事件，命中绑定则发 `triggered`，未命中且
   `propagateUnhandled=false` 时**消费但不冒泡**；
3. `capturesPointer=false` 或未命中任何作用域 → 事件交给 QML 控件，
   **不进入全局动作表**；
4. 全局 ActionMap 只保留键盘/手柄；文本输入仍最高优先；
5. `captureTriggers` 可让容器只接管部分输入（如仅 `["WheelUp","WheelDown","Secondary"]`），
   左键仍然交给子控件；
6. 未来给组件加行为，只需在 `InputScope.bindings` 里加一条
   `{ trigger, action }`，或在 `onTriggered` 里接自定义回调。

## 3. 手势合成

**手势识别是框架/交互层的职责，三个平台共用一份实现。**

| 手势 | 参数 | 产生 | 备注 |
|---|---|---|---|
| `Tap` | 释放位移 ≤ 8dp，时长 < 500ms | 主点击（视频区 = 播放/暂停） | |
| `DoubleTap` | 两次 Tap 间隔 ≤ 300ms，位移 ≤ 24dp | 双击（视频区 = 全屏） | |
| `LongPress` | 按住 ≥ 500ms，位移 ≤ 8dp | **合成 `PointerButton::Secondary`** | **仅触摸/笔**；鼠标长按不合成 |
| `Pan` | 位移 > 8dp 后持续 | 拖动 | 进度条/音量/亮度 |
| `Pinch` | 两指，比例变化 > 5% | 缩放 | 桌面触控板走 Qt 原生手势 |
| `Swipe` | 快速滑动，速度 > 800dp/s | 翻页/切集 | 可关闭 |

### 3.1 长按 = 右键（强制统一）

无论来源是 Windows 触屏、Android 触屏还是鼠标右键，最终都产生 **同一个** `Secondary` 事件：

```
Windows 触屏 press-and-hold ─┐
Android 触屏 long press      ├─→ GestureRecognizer ─→ Secondary
鼠标右键                      ┘
手柄 Y / △                    ─→ ActionMap 直接绑 Secondary 语义
```

**实现要求：**

1. **不关闭系统的手势合成**（那需要平台代码，违反 C2）。改为在 `GestureRecognizer` 内做**去重**：同一位置 250ms 内收到第二个 `Secondary` 只派发一次。这样 Windows 系统合成的右键与本层合成的长按不会双触发。
2. 长按触发时给触觉/视觉反馈：桌面高亮，移动设备短震动（`DeviceClass::Touch` 且有震动能力时）。
3. 长按**不得**同时触发 `Pan`。一旦位移超过 8dp，取消长按计时。
4. 系统手势拦截（`SetGestureConfig`）是 v1.0 的可选优化，位于 `src/platform/windows`，不属于交互层。

## 4. 焦点模型

### 4.1 三种输入模式

| 模式 | 触发 | 表现 |
|---|---|---|
| `Pointer` | 鼠标/触摸 | 不显示焦点环；hover 反馈可用 |
| `Keyboard` | 任意按键 | 显示焦点环；Tab/方向键遍历 |
| `Gamepad` | 手柄任意键 | 显示焦点环；十字键/左摇杆空间导航 |

模式由 **最后使用的设备类别** 决定，与平台无关。切换逻辑在 `InputRouter` 中统一实现（`focusVisible` 属性）。

### 4.2 焦点环规范

| 属性 | 值 |
|---|---|
| 颜色 | `Theme.focus`（#4DA3FF），对比度 ≥ 3:1 |
| 宽度 | 2dp，外扩 2dp |
| 可见条件 | `focusVisible == true` 且控件 `focusable` |
| 动画 | 120ms 淡入，不位移 |

### 4.3 导航

| 输入 | v0.1 行为 | v1.0 |
|---|---|---|
| Tab / Shift+Tab | Qt 默认遍历顺序 | 同 |
| 方向键（Keyboard） | 交给获得焦点的控件（进度条等） | 同 |
| 方向键（Gamepad） | 映射为 Tab/Shift+Tab | 空间导航（按几何最近） |
| 手柄 B / Esc | 返回上一层 | 同 |

> v0.1 手柄导航用线性遍历是**已知简化**，记录在 [13](13-design-review.md) 的遗留项。

## 5. 反馈规范

反馈按**设备类别**决定，不按平台：

| 设备 | 按下 | 悬停 | 长按 | 震动 |
|---|---|---|---|---|
| Mouse | 高亮 + 100ms 缩放 | 有 hover 态 | 不适用 | 无 |
| Touch | 按下高亮（经典样式，无涟漪） | **无** | 高亮 + 可选震动 | 有则触发 |
| Pen | 高亮 | 有 | 高亮 | 无 |
| Keyboard | 焦点环高亮 | 无 | 无 | 无 |
| Gamepad | 焦点环脉冲 + 提示条 | 无 | 无 | 有则触发 |

### 5.1 点击区域

| 设备 | 最小尺寸 |
|---|---|
| `hasTouch` | 44 × 44 dp |
| 仅指针 | 26 × 26 dp（工具栏按钮） |
| 间距 | ≥ 4dp |

切换是**运行时**的：Windows 触摸屏笔记本插鼠标时按 26dp，一摸屏幕立刻切到 44dp。这就是“平台无关、设备相关”的具体体现。

## 6. 延迟预算

| 阶段 | 预算 |
|---|---|
| 设备 → 框架事件 | < 16ms |
| 框架 → InputRouter → UI 状态 | < 16ms |
| UI 状态 → 画面（含场景图） | < 32ms |
| **合计（输入到视觉反馈）** | **< 100ms** |

要求：
- `InputRouter` 中不做 IO、不做字符串分配。
- 进度条拖动时**不做**逐帧 seek，使用 60ms 节流 + 松手提交（见 [05](05-actions-and-bindings.md)）。
- 不使用“等待后端确认再更新 UI”的模式；UI 乐观更新，后端状态回来后再校正。

## 7. 禁止清单

| 禁止 | 原因 |
|---|---|
| 在 QML 中写 `Qt.platform.os === "android"` | 违反 C2 |
| 用 `MouseArea` 处理触摸并依赖 `pressed` 的鼠标语义 | 触摸语义不同，必须用 `MultiPointTouchArea` 或统一 `PointerHandler` |
| 以 hover 作为唯一入口 | 触摸设备无 hover |
| 依赖右键作为唯一菜单入口 | 无鼠标时不可达 |
| 依赖 `Alt+F4` 作为唯一退出入口 | 无键盘时不可达 |
| 自己实现文本编辑 | 见 [04](04-text-input.md) |
| 在每个页面各自处理返回键 | 必须走 `ContextStack` |
