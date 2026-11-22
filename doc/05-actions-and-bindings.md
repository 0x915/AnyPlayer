# 05 · 动作与绑定（ActionMap）

> 这是“交互一致性”的核心实现层。
> **绑定表里没有平台列。** 出现平台列即视为设计错误。

## 1. 概念

```
设备事件 InputEvent
   ↓  GestureRecognizer / 手势合成
Trigger（键、指针、滚轮、手柄键、轴、手势）
   ↓  ContextStack 决定谁先看
ActionMap 查找绑定
   ↓
ActionId（意图）
   ↓  派发
PlayerService（播放控制） | UiActionBus（界面） | Shortcut（快捷键）
```

## 2. 动作清单（v0.1）

| 分组 | ActionId | 说明 |
|---|---|---|
| 应用 | `AppOpen` | 打开文件/地址 |
| | `AppQuit` | 退出 |
| | `AppSettings` | 设置 |
| | `AppAbout` | 关于/帮助 |
| | `AppFullscreen` | 切换全屏 |
| 播放 | `PlaybackToggle` | 播放/暂停 |
| | `PlaybackStop` | 停止 |
| | `PlaybackSeekBackSmall` | -5s |
| | `PlaybackSeekFwdSmall` | +5s |
| | `PlaybackSeekBackLarge` | -30s |
| | `PlaybackSeekFwdLarge` | +30s |
| | `PlaybackVolumeUp` / `Down` | ±5% |
| | `PlaybackMute` | 静音切换 |
| | `PlaybackSpeedUp` / `Down` | ±0.25x，0.25–4.0 |
| 轨道 | `TrackNextAudio` | 下一个音轨 |
| | `TrackNextSubtitle` | 下一个字幕 |
| | `TrackToggleSubtitle` | 字幕开关 |
| 界面 | `UiBack` | 返回（关弹窗/退出全屏/回首页） |
| | `UiConfirm` | 确认 |
| | `UiToggleControls` | 显示/隐藏控制条 |
| | `UiContextMenu` | 打开上下文菜单 |
| | `UiFocusNext` / `Prev` | 焦点遍历 |

> 新增动作必须同时更新本表与实现中的 `ActionId` 枚举，否则 CI 失败。

## 3. 上下文栈

| 上下文 | 何时入栈 | 行为 |
|---|---|---|
| `Global` | 永远在最底 | 应用级快捷键 |
| `Player` | 进入播放页 | 播放控制（兜底） |
| `PlayerControlsVisible` | 控制条显示且焦点在控制条内 | 手柄/键盘用于激活与导航 |
| `PlayerControlsHidden` | 控制条隐藏 | 手柄/键盘用于播放控制 |
| `Dialog` | 打开模态弹窗/菜单 | 只响应 `UiBack`、`UiConfirm`、导航 |
| `TextInput` | 文本控件获得焦点 | **吞掉除** `Esc`/`Enter`/`Tab` 外的所有键 |

规则：
1. **QML 控件的本地处理器优先。** 按钮、进度条等控件自己消费的事件不进入 ActionMap；只有未被消费的事件才向上冒泡到 ActionMap。这保证“点击按钮”不会同时触发同键的全局动作。
2. 从栈顶向下查找，**第一个命中的绑定生效**；
3. 命中后不再向下传递；
4. `TextInput` 的白名单固定为 `{Escape, Enter, Tab}`，不得扩展；
5. 栈只由 UI 状态变化驱动（进入页面/打开弹窗/聚焦输入框/控制条显隐），不得由后端驱动。

## 4. 匹配规则

### 4.1 修饰键

| 触发类型 | 规则 |
|---|---|
| 带修饰键的快捷键（`Ctrl+O`） | `Ctrl`/`Alt`/`Meta` 必须**精确等于**绑定值；`Shift` 必须精确匹配 |
| 无修饰键的快捷键（`Space`） | 不得按住 `Ctrl`/`Alt`/`Meta`；`Shift` 忽略 |
| `AltGr` | 优先判断：若 `mods` 含 `AltGr`，则**不**匹配 `Ctrl+Alt` 的绑定 |

### 4.2 键的两种身份

| 绑定方式 | 匹配字段 | 使用场景 |
|---|---|---|
| `Key`（默认） | `key`（逻辑键） | 所有快捷键 |
| `PhysicalKey` | `scanCode` | WASD/游戏化操作（v0.1 未使用） |

### 4.3 指针与手势

| Trigger | 产生条件 |
|---|---|
| `Primary` | 按下并释放，位移 ≤ 8dp |
| `Secondary` | 鼠标右键 **或** 长按 500ms（三平台统一） |
| `DoubleTap` | 两次 Tap 间隔 ≤ 300ms |
| `WheelUp/Down` | `scrollY` 累计 ≥ ±1.0 |
| `Pan` | 拖动开始（供进度条等控件使用，不进 ActionMap） |

### 4.4 手柄

| Trigger | 说明 |
|---|---|
| `GamepadButton(b)` | 去抖 16ms |
| `GamepadAxisDir(axis, dir, threshold=0.5)` | 用于十字键替代 |
| `GamepadChord(b1, b2)` | v0.1 不用，预留 |

## 5. 默认绑定表（唯一一份，无平台列）

### 5.1 Global

| 触发 | 动作 | 备注 |
|---|---|---|
| `Ctrl+O` | `AppOpen` | |
| `Ctrl+,` | `AppSettings` | |
| `F1` | `AppAbout` | |
| `Ctrl+Q` | `AppQuit` | |
| `Alt+F4` | `AppQuit` | 由窗口管理器处理；键盘通道可用时走同一动作 |
| `Esc` | `UiBack` | 全局兜底；Dialog/Player 上下文优先 |
| `F11` / `Alt+Enter` | `AppFullscreen` | |
| `MediaPlayPause` | `PlaybackToggle` | 媒体键 |
| `MediaStop` | `PlaybackStop` | |
| `VolumeUp/Down/Mute`（媒体键） | 对应音量动作 | 若系统已处理则避免双触发 |

### 5.2 Player

> **指针绑定不在全局 ActionMap 中**：单击/双击/右键/长按/滚轮定义在
> `InputScope(scopeId="video")` 的 `bindings` 里（见 [02](02-interaction-model.md) §2.3）。
> 下表是视频作用域的默认绑定；全局 ActionMap 只保留键盘与手柄。

| 触发 | 动作 | 备注 |
|---|---|---|
| `Space` / `K` | `PlaybackToggle` | |
| `Left` | `PlaybackSeekBackSmall` | -5s |
| `Right` | `PlaybackSeekFwdSmall` | +5s |
| `Ctrl+Left` | `PlaybackSeekBackLarge` | -30s |
| `Ctrl+Right` | `PlaybackSeekFwdLarge` | +30s |
| `Up` / `Down` | `PlaybackVolumeUp` / `Down` | |
| `M` | `PlaybackMute` | |
| `[` / `]` | `PlaybackSpeedDown` / `Up` | |
| `F` | `AppFullscreen` | |
| `Esc` | `UiBack` | 先退全屏，再退出播放页 |
| `C` | `TrackToggleSubtitle` | |
| `V` | `TrackNextSubtitle` | |
| `B` | `TrackNextAudio` | |
| `DoubleTap`（画面） | `AppFullscreen` | 桌面/触摸一致 |
| `Primary`（画面单击） | `PlaybackToggle` | 左键/触摸单击；延迟 300ms 以区分双击 |
| `Secondary`（画面） | `UiContextMenu` | 鼠标右键 / 长按（长按已在手势层合成为 Secondary） |
| `Shift+F10` | `UiContextMenu` | 键盘上下文菜单键 |
| `WheelUp/Down`（画面） | `PlaybackVolumeUp` / `Down` | |
| `Shift+Wheel`（画面） | `PlaybackSeekFwdSmall` / `BackSmall` | 横向/纵向均可 |

**`PlayerControlsHidden` 子上下文（控制条隐藏时）：**

| 触发 | 动作 |
|---|---|
| `Gamepad South` | `PlaybackToggle` |
| `Gamepad East` | `UiBack` |
| `Gamepad West` | `UiToggleControls` |
| `Gamepad North` | `UiContextMenu` |
| `Gamepad Start` | `PlaybackToggle` |
| `Gamepad Back` | `UiBack` |
| `Gamepad LB/RB` | `PlaybackSeekBackLarge` / `FwdLarge` |
| `Gamepad Dpad L/R` | `PlaybackSeekBackSmall` / `FwdSmall` |
| `Gamepad Dpad U/D` | `PlaybackVolumeUp` / `Down` |

**`PlayerControlsVisible` 子上下文（控制条显示时）：**

| 触发 | 动作 |
|---|---|
| `Left` / `Right` | `UiFocusPrev` / `UiFocusNext` |
| `Up` / `Down` | `UiFocusUp` / `UiFocusDown` |
| `Space` / `Enter` | `UiConfirm` |
| `Gamepad South` | `UiConfirm` |
| `Gamepad East` | `UiBack` |
| `Gamepad West` | `UiToggleControls` |
| `Gamepad North` | `UiContextMenu` |
| `Gamepad Dpad L/R/U/D` | `UiFocusNext` / `Prev` / 上 / 下（焦点导航） |
| `Gamepad Start` | `PlaybackToggle` |
| `Gamepad LB/RB` | `PlaybackSeekBackLarge` / `FwdLarge` |

> 方向键在控制条隐藏时是 seek/音量，在控制条可见时是焦点导航——这正是 ContextStack 存在的理由。

### 5.3 Dialog

| 触发 | 动作 |
|---|---|
| `Esc` | `UiBack` |
| `Enter` | `UiConfirm` |
| `Tab` / `Shift+Tab` | `UiFocusNext` / `Prev` |
| `Gamepad South` | `UiConfirm` |
| `Gamepad East` | `UiBack` |

### 5.4 TextInput

| 触发 | 动作 |
|---|---|
| `Esc` | 退出编辑（弹栈） |
| `Enter` | 提交 |
| `Tab` | 下一个字段 |
| 其余 | **全部交给 `TextInput`** |

## 6. 上下文切换的语义歧义处理

`Gamepad South` 在 Player 上下文有两个含义（`PlaybackToggle` 与 `UiConfirm`）。处理方式：

- 拆成两个子上下文：`PlayerControlsHidden` 与 `PlayerControlsVisible`；
- 控制条可见时，焦点默认在播放按钮上，`South` = 激活焦点控件（`UiConfirm`）；
- 控制条隐藏时，`South` = `PlaybackToggle`。
- 控制条显示/隐藏由 `PlayerView` 状态驱动，**不引入平台判断**。

## 7. 派发实现（伪代码）

```cpp
bool ActionMap::dispatch(const InputEvent& e, const ContextStack& ctx) {
    if (auto* top = ctx.top(); top && top->swallowKeys && !isWhitelisted(e))
        return true;                      // 文本输入独占

    for (auto* c : ctx.fromTopToBottom()) {
        for (const auto& b : bindingsFor(c)) {
            if (matches(b.trigger, e))
                return actionBus_.dispatch(b.action, e);
        }
    }
    return false;
}
```

`ActionBus::dispatch` 只做一件事：把 `ActionId` 转成对 `PlayerService` 或界面控制器的调用。**不做业务判断。**

## 8. 重绑定（v0.2）

| 要求 | 说明 |
|---|---|
| 存储 | `QSettings`，键为 `keybindings/<ActionId>` |
| 冲突检测 | 同上下文内同一 Trigger 绑定两个动作 → 拒绝并提示 |
| 保留键 | 系统保留键（`DeviceProfile::undeliverable`）允许绑定，但标注“当前设备不可达” |
| 恢复默认 | 提供按钮 |

## 9. 节流与合并

| 场景 | 规则 |
|---|---|
| 进度条拖动 | 60ms 节流，松手提交最终值 |
| 音量连按 | 每次 +5%，50ms 内合并 |
| Seek 连按 | 累加目标位置，150ms 后一次性提交 |
| 倍速连按 | 立即生效（无 IO） |

## 10. 测试用例

| 用例 | 期望 |
|---|---|
| `Ctrl+O` | `AppOpen` |
| `Ctrl+Shift+O` | 不匹配 `AppOpen`（除非显式绑定） |
| `AltGr+Q` | 不匹配 `Ctrl+Alt` 绑定 |
| 文本输入中按 `Space` | 不触发 `PlaybackToggle` |
| 文本输入中按 `Esc` | 退出编辑，不退出播放页 |
| `Secondary`（右键）与 `LongPress` | 都派发 `UiContextMenu` |
| Gamepad 控制条可见时按 South | `UiConfirm` |
| 两个绑定冲突 | 加载时报警并保留默认 |
