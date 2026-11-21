# 09 · UI 规格（现代 MPC-HC 深色）

> 视觉目标：现代化 MPC-HC —— **无顶部菜单栏、无底部状态栏**，
> 深色界面、细进度条、图标工具栏、右侧可扩展面板。

## 1. 布局

```
┌──────────────────────────────────────────────────────────┐
│ sample.mp4 - cpAnyPlayer                       [_][□][X] │  系统标题栏
├───────────────────────────────────────┬──────────────────┤
│                                       │ 播放列表      [×] │
│                                       ├──────────────────┤
│              视频画面                  │                  │
│          （原生窗口 / 保持比例）        │   可扩展容器       │
│                                       │   （后续放列表、    │
│                                       │    媒体信息等）     │
├───────────────────────────────────────┴──────────────────┤
│ ◄━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━► │  细进度条
├──────────────────────────────────────────────────────────┤
│ [打开][⏪][⏮][▶][■][⏭][⏩] 0:12/3:45      🔊 ━━ 70% [列表][全屏][设置] │
└──────────────────────────────────────────────────────────┘
```

| 区域 | 高度 | 说明 |
|---|---|---|
| 视频区 | 自适应 | 黑底，mpv 保持比例 |
| 侧面板 | 320dp | 可开关，全屏时隐藏 |
| 进度条 | 18dp | 悬停加粗，拖动时显示手柄 |
| 工具栏 | 44dp | SVG 单色图标 |

**没有菜单栏、没有状态栏**：所有命令通过右键菜单、工具栏和快捷键进入。

### 1.1 无系统窗口外壳

窗口使用 `Qt.FramelessWindowHint`，标题栏自绘：

| 元素 | 规格 |
|---|---|
| 标题栏高度 | 36dp |
| 应用图标 | 18dp |
| 标题 | 单行，省略号 |
| 窗口按钮 | 最小化 / 最大化 / 关闭，46×36dp |
| 关闭悬停 | `#C42B1C` |
| 拖动 | `DragHandler` → `window.startSystemMove()` |
| 双击标题 | 最大化 / 还原 |
| 边缘缩放 | 四边 + 四角，5–10dp 命中区，`startSystemResize` |
| 最大化 | 按当前屏幕**工作区**（排除任务栏），不使用 `showMaximized` |

- 全屏时标题栏隐藏；
- 最大化后禁用缩放手柄。

### 1.2 高分屏

| 项 | 实现 |
|---|---|
| DPI 感知 | 内嵌 manifest：`PerMonitorV2` + `true/pm` + `longPathAware` |
| 分数缩放 | `HighDpiScaleFactorRoundingPolicy::PassThrough`（125% / 150% / 175% / 200%） |
| QML 尺寸 | 全部 dp，Qt 自动按 DPR 渲染 |
| 图标 | SVG `sourceSize=64`，任意 DPR 下清晰 |
| 原生视频子窗口 | `mapToScene × effectiveDevicePixelRatio`，DPI 变化时 `ItemDevicePixelRatioHasChanged` 重新同步 |
| 窗口尺寸 | 逻辑像素持久化（`ui/windowWidth/Height`），启动时限制在工作区内并居中 |
| 工作区 | `QScreen::availableGeometry / devicePixelRatio`（本平台 QScreen 返回物理像素） |

实测（系统 150%）：`QT_SCALE_FACTOR=1.25/2` 时
`osd-dimensions` 与子窗口尺寸严格按 DPR 换算，视频居中无错位。

## 2. 工具栏

| 顺序 | 图标 | 行为 |
|---|---|---|
| 1 | folder | 打开文件（Ctrl+O） |
| 2 | rewind | 后退 30 秒 |
| 3 | prev | 后退 5 秒 |
| 4 | play / pause | 播放 / 暂停（随状态切换） |
| 5 | stop | 停止 |
| 6 | next | 前进 5 秒 |
| 7 | forward | 前进 30 秒 |
| — | 时间 | `当前 / 总时长` |
| 右 | volume / mute | 静音切换 |
| 右 | 音量滑块 | 0–100，右侧显示百分比 |
| 右 | playlist | 侧面板开关（激活高亮） |
| 右 | fullscreen | 全屏 / 退出全屏 |
| 右 | settings | 选项 |

要求：
- 图标为 **单色 SVG**（`qrc:/icons/*.svg`），不使用彩色 emoji；
- hover 显示浅色背景与 tooltip；
- 触摸设备上按钮 44dp，桌面 34dp；
- 平板/手机竖屏时可横向滚动（后续）。

## 3. 右键菜单

无菜单栏，右键菜单承担完整命令入口：

```
打开文件…
打开地址…
────────────
播放 / 暂停
停止
────────────
后退 5 秒 / 前进 5 秒
后退 30 秒 / 前进 30 秒
逐帧            ▸  上一帧 / 下一帧
字幕            ▸  显示字幕（✓） / 下一字幕轨道 / 字幕选项…
音频            ▸  静音 / 下一音频轨道 / 音量 ±5%
视频            ▸  全屏 / 视频信息… / 画面选项…
画面            ▸  上采样 ▸ / 锐化 ▸ / 去色带 ▸
────────────
播放列表（✓）
选项…
退出
```

- 在**指针位置**弹出；
- 鼠标右键、触摸长按（500ms）、手柄 Y 都触发；
- `popupType: Popup.Window`，保证覆盖原生视频窗口。

## 4. 视频区交互

| 输入 | 行为 |
|---|---|
| **左键单击** | 播放 / 暂停（延迟 300ms 以区分双击） |
| **左键双击** | 全屏 / 退出全屏 |
| 右键 | 上下文菜单 |
| 触摸单击 | 播放 / 暂停 |
| 触摸双击 | 全屏 |
| 触摸长按 | 上下文菜单 |
| 滚轮 | 音量 ± |
| 拖放文件 | 打开 |

> 左键必须有效：单击延迟派发，双击不触发暂停。

## 5. 侧面板（容器）

`SidePanel.qml` 是一个**纯容器**：

```qml
SidePanel {
    title: qsTr("播放列表")
    onCloseRequested: app.sidePanelVisible = false

    // 默认属性：往这里放任何内容
    Column { ... }
}
```

| 契约 | 说明 |
|---|---|
| `title` | 头部标题 |
| `default property alias content` | 内容区，调用方自由填充 |
| `closeRequested` | 头部关闭按钮 |
| 宽度 | 由使用方设置（默认 320dp） |
| 状态 | `ui/sidePanel` 持久化，工具栏按钮切换 |

当前放的是空状态提示；后续可替换为播放列表、媒体信息、章节、字幕列表等。

## 6. 选项窗口

深色模态窗口：左侧分类 + 右侧滚动页面 + 确定/取消/应用。

| 分类 | 内容 |
|---|---|
| 播放器 | 记住播放位置 |
| **画面** | 渲染/HDR 信息；上采样/下采样/色度；抗振铃、锐化、去色带、插帧、去隔行；伽马/对比度/亮度/饱和度；色调映射；抖动 |
| 音频 | 默认音量、启动静音、直通（禁用） |
| 字幕 | 默认显示、字号 |
| 界面 | 全屏自动隐藏时间、语言（只读） |
| 快捷键 | 动作目录（由 `app.actionCatalog()` 提供） |
| 关于 | 版本、许可、架构 |

- `Esc` 关闭；
- 未修改时“应用”禁用；
- 取消丢弃草稿；
- “画面”页可滚动。

## 7. 设计令牌

```js
bg           = "#141414"
face         = "#1E1E1E"   // 工具栏 / 面板
faceHover    = "#2F2F2F"
facePressed  = "#3A3A3A"
panel        = "#1A1A1A"
text         = "#E8E8E8"
textDim      = "#9A9A9A"
accent       = "#4DA3FF"
highlight    = "#2F6FBE"
border       = "#333333"
menuBg       = "#262626"
videoBg      = "#000000"
fontPx       = 12
toolSize     = 34
```

- 圆角 4–8dp；无重阴影；
- 图标采用单色 SVG，行高 26dp；
- 选中态蓝底白字，焦点框 1px accent。

## 8. 组件

```
components/
├─ MpcButton.qml          文本按钮（对话框）
├─ MpcIconButton.qml      SVG 图标按钮（工具栏）
├─ MpcComboBox.qml        深色下拉框
├─ MpcCheckBox.qml        深色复选框
├─ MpcContextMenu.qml     右键菜单（完整命令）
├─ MpcControlBar.qml      底部工具栏
├─ MpcGroupBox.qml        分组框
├─ MpcMenu.qml            菜单容器（Popup.Window）
├─ MpcMenuItem.qml        菜单项
├─ MpcMenuSeparator.qml   分隔线
├─ MpcSeekBar.qml         细进度条
├─ MpcSlider.qml          通用滑块
├─ MpcTextField.qml       深色输入框
├─ SidePanel.qml          右侧面板容器
├─ VideoSurface.qml       视频槽位（原生 / FBO 自动选择）
├─ VideoSurfaceNative.qml Windows 原生窗口
└─ VideoSurfaceFbo.qml    其他平台回退
```

## 9. 快捷键与手势框架（只做框架）

**输入捕获 → 归一化 → ActionId → 内部预设行为**：

```
Qt 事件 / SDL3 手柄 / 触摸
    → InputEvent（设备类别）
    → GestureRecognizer（单击/双击/长按）
    → ContextStack（TextInput > Dialog > PlayerControls > Player > Global）
    → ActionMap（Trigger → ActionId）
    → AppController / PlayerService（预设行为）
```

- 动作目录通过 `app.actionCatalog()` 暴露（id / 名称 / 分组 / 默认绑定）；
- 当前绑定是内置默认值，后续可通过设置覆盖，不需要改业务代码；
- 触摸手势已映射到同一套 Action：
  - 单击 → `Playback.Toggle`
  - 双击 → `App.Fullscreen`
  - 长按 → `Ui.ContextMenu`
  - 滚轮/滑动 → 音量（后续）

## 10. 设备适配

| 设备 | 行为 |
|---|---|
| 鼠标 | hover 高亮；右键菜单；左键播放/暂停 |
| 触摸 | 44dp 按钮；长按菜单；无 hover |
| 键盘 | 全量快捷键；焦点框可见；Esc 返回 |
| 手柄 | A 确认 / B 返回 / Y 菜单 / 十字键导航 |

## 11. 无障碍

| 要求 | 实现 |
|---|---|
| 对比度 | `#E8E8E8` on `#1E1E1E` ≈ 13:1 |
| 图标按钮名称 | `Accessible.name`（tooltip 或文本） |
| 焦点可见 | 1px accent 焦点框 |
| 字体缩放 | Qt DPI |

## 12. 动效

| 场景 | 时长 |
|---|---|
| 菜单弹出 | 0ms |
| 工具栏显隐 | 0ms |
| Toast | 120ms 淡入淡出 |

## 13. 已知简化

| 项 | 说明 |
|---|---|
| 快捷键重绑定 UI | 框架已就绪，UI 后续提供 |
| 侧面板内容 | 目前是空状态，容器可扩展 |
| Alt 助记键 | 无菜单栏，不需要 |
| 多语言 | 仅简体中文 |
