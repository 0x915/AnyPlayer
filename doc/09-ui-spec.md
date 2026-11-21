# 09 · UI 规格

> UI 只做两件事：渲染 `PlayerStatus`、发出 `PlayerCommand`。
> **不出现任何平台判断。**

## 1. 屏幕

| 屏幕 | 用途 | v0.1 |
|---|---|---|
| `HomeScreen` | 打开文件、最近播放、打开 URL | ✅ |
| `PlayerScreen` | 视频 + 控制条 + 上下文菜单 | ✅ |
| `SettingsScreen` | 播放、字幕、音频、关于渲染信息 | ✅（只读为主） |
| `AboutScreen` | 版本、许可、第三方组件 | ✅ |
| `ErrorScreen` | 致命错误 | ✅（覆盖式） |

## 2. 响应式断点（按窗口宽度，不按设备）

| 断点 | 宽度 | 布局 |
|---|---|---|
| `compact` | < 600 dp | 单列，按钮更大，控制条贴底，可选竖屏 |
| `medium` | 600–1024 dp | 控制条贴底，侧栏折叠 |
| `expanded` | > 1024 dp | 视频居中，控制条浮层，详情侧栏 |

断点实现为 `Theme.breakpoint` 只读属性，由窗口宽度计算。**与平台无关。**

## 3. 设计令牌

```qml
// theme/Theme.qml
readonly property color bg:          "#101114"
readonly property color surface:     "#1A1C21"
readonly property color surfaceHigh: "#24272E"
readonly property color text:        "#F2F3F5"
readonly property color textDim:     "#9AA0A6"
readonly property color accent:      "#4DA3FF"
readonly property color focus:       "#4DA3FF"
readonly property color danger:      "#FF5C5C"

readonly property int radiusS: 6
readonly property int radiusM: 10
readonly property int radiusL: 16

readonly property int spacingXS: 4
readonly property int spacingS:  8
readonly property int spacingM:  16
readonly property int spacingL:  24

readonly property int fontS: 12
readonly property int fontM: 14
readonly property int fontL: 20
readonly property int fontXL: 28

readonly property int hitMin: DeviceProfile.hasTouch ? 48 : 32
readonly property int durationFast: 120
readonly property int durationMed:  200
```

## 4. 组件

| 组件 | 基于 | 要求 |
|---|---|---|
| `CpapButton` | `Button` + `TapHandler` | 支持 Primary / Secondary（含长按合成）；按下态；焦点环 |
| `CpapIconButton` | 同上 | 必须提供 `Accessible.name` |
| `CpapSlider` | `Slider` + `DragHandler` | 拖动节流 60ms；键盘 ←/→ 步进 |
| `CpapTextField` | `TextField` | 见 [04](04-text-input.md) |
| `CpapContextMenu` | `Popup` | 键盘/手柄可导航；`Esc`/`B` 关闭 |
| `CpapToast` | `Popup` | 2s 自动消失；不抢焦点 |
| `CpapFocusRing` | `Rectangle` | 2dp，120ms 淡入 |
| `SeekBar` | 自绘 | 缓冲区间、已播区间、悬停时间预览（无触屏时） |
| `ControlBar` | 组合 | 自动隐藏；显示时焦点落在播放按钮 |
| `VideoSurface` | `MpvVideoItem` | 只负责显示，不处理输入 |

## 5. 控制条行为

| 事件 | 行为 |
|---|---|
| 播放中，任意输入 | 显示控制条，重置 3s 计时 |
| 播放中，3s 无输入 | 隐藏（200ms 淡出），同时隐藏光标（仅指针设备） |
| 暂停 | 始终显示 |
| 指针在控制条上 | 不隐藏 |
| 键盘/手柄操作 | 显示，且焦点环可见 |
| 打开菜单/弹窗 | 保持显示，暂停自动隐藏 |

**实现要求：** 计时器由 `PlayerScreen` 统一管理，不依赖平台。

## 6. 视频区域手势

| 手势 | 区域 | 动作 | 版本 |
|---|---|---|---|
| 双击 | 画面 | 全屏切换 | v0.1 |
| 长按 / 右键 | 画面 | 上下文菜单 | v0.1 |
| 滚轮 | 画面 | 音量 | v0.1 |
| 水平拖动 | 画面 | 进度预览 + 松手 seek（仅触摸） | v0.2 |
| 左侧上下滑 | 画面左 1/3 | 亮度（可选） | v0.2 |
| 右侧上下滑 | 画面右 1/3 | 音量 | v0.2 |
| 双指捏合 | 画面 | 缩放 | v1.0 |

**约束：** 触摸手势与鼠标拖动互斥，按 `DeviceClass` 分派，不按平台。

## 7. 组件状态矩阵

| 状态 | 视觉 |
|---|---|
| Normal | `surface` 背景，`text` 前景 |
| Hover（仅指针设备） | 背景提亮 8% |
| Pressed | 背景提亮 16%，缩放 0.98（100ms） |
| FocusVisible | 2dp `focus` 环，外扩 2dp |
| Disabled | 40% 不透明度，不响应输入 |
| Pressed + FocusVisible | 同时生效 |

## 8. 排版

| 用途 | 字号 | 字重 |
|---|---|---|
| 标题（屏幕名） | 28 | 600 |
| 分区标题 | 20 | 600 |
| 正文 | 14 | 400 |
| 辅助信息 | 12 | 400 |
| 时间码 | 14 | 500，等宽数字 |

字体：优先系统 UI 字体（`Qt.application.font`），**不打包字体**（减少体积与许可问题）。

## 9. 无障碍

| 要求 | 实现 |
|---|---|
| 对比度 ≥ 4.5:1 | 主题色已校验 |
| 控件可聚焦 | `focusPolicy: Qt.StrongFocus` |
| 名称 | `Accessible.name` / `Accessible.description` |
| 状态 | `Accessible.checked` / `Accessible.pressed` |
| 字体缩放 | 使用 `font.pixelSize` 相对 `Theme.fontM` 的比例 |
| 减少动效 | v0.1 恒为 `false`（Qt 6.8 无跨平台查询 API，见 [13](13-design-review.md) R-12）；v0.2 由平台适配器上报 |

## 10. 国际化

| 项 | 规则 |
|---|---|
| 源语言 | 简体中文 |
| 机制 | `qsTr()` + Qt Linguist `.ts` |
| 默认 | 跟随系统，回退中文 |
| 时间格式 | `Qt.formatTime`，跟随区域设置 |
| 布局 | 所有文本允许换行，禁止固定宽度 |

## 11. QML 模块结构

```
src/ui/qml/
├─ Main.qml
├─ screens/
│  ├─ HomeScreen.qml
│  ├─ PlayerScreen.qml
│  ├─ SettingsScreen.qml
│  └─ AboutScreen.qml
├─ components/
│  ├─ CpapButton.qml
│  ├─ CpapSlider.qml
│  ├─ CpapTextField.qml
│  ├─ CpapContextMenu.qml
│  ├─ CpapToast.qml
│  ├─ SeekBar.qml
│  ├─ ControlBar.qml
│  └─ VideoSurface.qml
└─ theme/
   ├─ Theme.qml
   └─ qmldir
```

## 12. 动效

| 场景 | 时长 | 曲线 |
|---|---|---|
| 控制条显示/隐藏 | 200ms | OutCubic |
| 按钮按下 | 100ms | OutQuad |
| 页面切换 | 240ms | OutCubic，位移 24dp |
| 首帧淡入 | 200ms | InOutQuad |
| 焦点环 | 120ms | Linear |

所有动效在“减少动效”开启时降级为 0ms。
