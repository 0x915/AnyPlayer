# 远程输入 HTTP 接口：Agent 使用指南

> 目标读者：外部自动化 Agent、MCP 工具、测试脚本、远程控制客户端。
> 接口版本：`v1`。实现位置：[http_input_server.cpp](../src/remote/http_input_server.cpp)、[remote_control.cpp](../src/remote/remote_control.cpp)、[RemoteCursor.qml](../src/ui/qml/components/RemoteCursor.qml)。

## 0. 一句话

用 `--remote-input` 启动播放器，拿 token 调 `http://127.0.0.1:7099/v1/*`；首次输入会自动接管系统输入，优先用语义动作和作用域坐标，截图**只用** `GET /v1/screenshot`，不要用桌面全局截图。

---

## 1. 启动与连接

### 1.1 启动

默认关闭，必须显式开启：

```powershell
# 默认 127.0.0.1:7099
.\build\cpap_app.exe --remote-input --remote-token <token> .\samples\sample.mp4

# 指定端口
.\build\cpap_app.exe --remote-input=7099 --remote-token <token>

# 指定绑定地址（默认回环；局域网访问需自行评估风险）
.\build\cpap_app.exe --remote-input --remote-bind=127.0.0.1 --remote-token <token>

# 不传 token 时会随机生成，并打印在启动日志里
.\build\cpap_app.exe --remote-input
```

启动日志会打印：

```text
[cpap] remote input: http://127.0.0.1:7099/v1 (token: <token>)
```

Android 可先转发：

```powershell
adb forward tcp:7099 tcp:7099
```

### 1.2 认证

除 `GET /v1/health` 外，所有接口都需要：

```http
Authorization: Bearer <token>
```

示例：

```powershell
$Base  = "http://127.0.0.1:7099"
$Token = "<token>"
$H = @{ Authorization = "Bearer $Token"; "Content-Type" = "application/json" }

Invoke-RestMethod "$Base/v1/health"
Invoke-RestMethod "$Base/v1/state" -Headers $H
```

```bash
curl -s -H "Authorization: Bearer $TOKEN" http://127.0.0.1:7099/v1/state
```

### 1.3 安全边界

- 默认只绑 `127.0.0.1`。
- 请求体上限 64KB；超过返回 `413`。
- 简单限流：约 200 请求/秒，超过返回 `429`。
- `Host` 在回环模式下必须是 `127.0.0.1` / `localhost` / `::1`。
- 带 `Origin` 的浏览器请求默认拒绝，返回 `403`。Agent 不要发送 `Origin`。
- token 只放在 `Authorization` 头里，不要放进 URL、日志、截图或提交到仓库。
- 局域网/公网暴露时，必须自行加防火墙、VPN 或反向代理；token 是唯一认证。

---

## 2. 推荐工作流

```text
GET  /v1/health          # 确认存活、PID、锁状态
GET  /v1/state           # 播放/UI/窗口/作用域/设备/光标
GET  /v1/catalog         # 动作、键、手势、设备名
GET  /v1/windows         # 窗口列表
GET  /v1/scopes          # 可寻址区域与坐标
POST /v1/control/lock    # 显式接管系统输入（推荐）
... 输入 / 截图 ...
POST /v1/control/unlock  # 结束后解锁
```

首次调用任意输入接口（`action/key/pointer/wheel/gamepad/gesture/batch/text`）会自动加锁，但**推荐先显式调用 `/v1/control/lock`**，这样 owner/lease 语义更清晰。

---

## 3. 锁：接管系统输入

### 3.1 加锁、续租、解锁

```http
POST /v1/control/lock
Content-Type: application/json

{"owner":"agent","leaseMs":60000}
```

- `leaseMs` 为 0 表示不过期；大于 0 时到期自动解锁。
- 长任务应每 `leaseMs/2` 调用一次：

```http
POST /v1/control/heartbeat
{"leaseMs":60000}
```

- 结束自动化时务必解锁：

```http
POST /v1/control/unlock
{"owner":"agent"}
```

- 首次输入自动加锁时使用软 owner `http`；显式 owner 可以直接接管，不会被 `409` 卡住。
- 如果不想自动加锁，在输入请求体加 `"lock": false`。

### 3.2 强制解锁

系统键盘**长按 ESC 1.5 秒**会强制解锁，并吞掉随后的 ESC release，避免误触发 `Ui.Back`。这是给人类用户的逃生口；Agent 不应依赖它。

### 3.3 锁到底挡住了什么

锁生效后，应用级事件过滤器会吞掉：

- 键盘、`ShortcutOverride`、`Shortcut`
- 鼠标按下/释放/双击/移动/滚轮/悬停
- 触摸与笔
- 原生手势、IME
- 拖放

HTTP 注入通过 `RemoteEventGuard` 旁路，仍然可以正常输入。

**注意：锁不会隐藏或冻结系统鼠标指针。** 指针仍会在屏幕上移动；判断 GUI 是否真的接收输入，要看 `/v1/control` 的 `swallowedEvents` 和 `/v1/state` 的 `pointerPos`。

### 3.4 诊断字段

```http
GET /v1/control
```

关键字段：

| 字段 | 含义 |
|---|---|
| `locked` | 当前是否锁定 |
| `owner` | 锁持有者；自动锁为 `http` |
| `leaseMs` | 租约；0 = 不过期 |
| `swallowedEvents` | 累计吞掉的系统输入事件数 |
| `lastBlockedType` | 最近吞掉的 `QEvent::Type` 数值 |

```http
GET /v1/state
```

`pointerPos` 是最后一次进入应用的指针位置（远程或原生）。

判断方法：

- 移动/点击鼠标时 `swallowedEvents` 增长，且 `pointerPos` 不变 → 输入已被挡；
- `swallowedEvents` 不增长，`pointerPos` 仍变化 → 事件没有经过 Qt 应用层，通常是原生窗口边框、其他进程窗口或旧二进制。

---

## 4. 查询状态与可寻址区域

### 4.1 `GET /v1/state`

包含：

- `player`：状态、位置、时长、音量、静音、速度、HDR、后端、错误
- `ui`：当前页面、全屏、控件可见、焦点、菜单、对话框、嵌入模式、是否远程控制
- `contexts`：上下文栈，例如 `PlayerControlsVisible / Player / Global`
- `deviceProfile`：是否触摸/鼠标/手柄
- `window` / `windows`：窗口几何、DPR、可见性、激活状态
- `scopes`：当前所有 `InputScope` 的窗口内矩形
- `control`：锁状态与吞事件诊断
- `cursor`：主窗口虚拟光标状态
- `pointerPos`：最后指针位置

### 4.2 `GET /v1/scopes`

每个作用域返回：

```json
{
  "id": "video",
  "window": "main",
  "x": 0, "y": 36, "width": 1000, "height": 602,
  "z": 0, "visible": true, "enabled": true
}
```

坐标是 **Qt 逻辑像素（窗口内坐标）**，不是桌面物理像素。优先使用 `target: {"scope":"video"}`，不要硬编码屏幕坐标。

常用 scope：`video`、`seekbar`、`toolbar`、`titlebar`、`sidepanel`。

### 4.3 `GET /v1/windows`

```json
[
  {"id":"main","visible":true,"width":1000,"height":700,"dpr":1.5},
  {"id":"options","visible":true,"width":820,"height":600}
]
```

`window` 字段可用于所有输入接口；截图可用 `?window=options`。

---

## 5. 输入接口

### 5.1 语义动作：`POST /v1/action`

**优先使用语义动作**，比坐标点击稳定。

```http
POST /v1/action
{"action":"Playback.Toggle"}
```

常用动作（完整列表见 `/v1/catalog` 或 `actionCatalog()`）：

| 动作 | 作用 |
|---|---|
| `Playback.Toggle` | 播放/暂停 |
| `Playback.Stop` | 停止 |
| `Playback.SeekBackSmall` / `SeekFwdSmall` | 小步进退 |
| `Playback.SeekBackLarge` / `SeekFwdLarge` | 大步进退 |
| `Playback.VolumeUp` / `VolumeDown` | 音量 |
| `Playback.Mute` | 静音开关 |
| `Playback.SpeedUp` / `SpeedDown` | 倍速 |
| `App.Fullscreen` | 全屏开关 |
| `App.Settings` | 打开选项 |
| `App.Open` / `App.OpenUrl` | 打开文件/URL 对话框（交互式，Agent 慎用） |
| `App.About` / `App.Quit` | 关于/退出 |
| `Ui.Back` / `Ui.Confirm` | 返回/确认 |
| `Ui.ToggleControls` / `Ui.ContextMenu` | 控件/右键菜单 |
| `Ui.FocusNext` / `FocusPrev` / `FocusUp` / `FocusDown` | 焦点移动 |

响应：

```json
{"ok":true,"handled":true,"action":"Playback.Toggle"}
```

未知动作返回 `404` 和 `error.code = unknown_action`。

### 5.2 键盘：`POST /v1/key`

```http
POST /v1/key
{"key":"Space","phase":"tap","mods":["ctrl"],"repeat":false}
```

- `phase`：`press` / `release` / `tap`（默认 `tap`）
- `key`：`Escape`、`Enter`、`Space`、`Tab`、方向键、`F1..F12`、`A..Z`、`Digit0..Digit9`、`MediaPlayPause`、`VolumeUp` 等
- `mods`：`Ctrl/Alt/Shift/Meta/AltGr`，数组或 `"Ctrl+Alt"` 字符串
- `text`：可选，按键同时提交文本（适合输入框）
- `t`：可选虚拟时间戳（ms），用于确定性回放

示例：切换静音

```http
POST /v1/key
{"key":"M","phase":"tap"}
```

### 5.3 指针：`POST /v1/pointer`

```http
POST /v1/pointer
{"op":"tap","x":500,"y":300,"device":"mouse"}
```

- `op`：`move` / `down` / `up` / `cancel` / `tap` / `doubletap` / `longpress` / `hover` / `drag` / `swipe`
- `device`：`mouse` / `touch` / `pen`（默认 `mouse`）
- `button`：`primary` / `secondary` / `tertiary` / `back` / `forward`
- `window`：目标窗口，默认 `main`
- `t`：虚拟时间戳

语义化手势优先用 `/v1/gesture`，只有需要精确按下/移动/抬起时才用 `/v1/pointer`。

#### 轨迹（hover / drag）

**鼠标有两种轨迹，触摸只有一种**——和真实设备语义一致：

| 设备 | 悬停轨迹（不按下） | 按下拖动 |
|---|---|---|
| `mouse` / `pen` | ✅ `op:"hover"` | ✅ `op:"drag"` |
| `touch` | ❌ 返回 `400 no_hover_for_touch` | ✅ `op:"drag"` |

悬停轨迹（鼠标从 A 浮到 B，不按下，会触发 QML 的 hover 高亮）：

```http
POST /v1/pointer
{"op":"hover","from":{"x":100,"y":100},"to":{"x":500,"y":300},"durationMs":400}
```

按下拖动（鼠标左键拖 / 触摸滑动）：

```http
POST /v1/pointer
{"op":"drag","x":200,"y":200,"to":{"x":600,"y":400},"durationMs":400,"device":"touch"}
```

两个 op 都支持：

| 字段 | 说明 |
|---|---|
| `from` / `x,y` | 起点；`hover` 省略 `from` 时用上一次指针位置 |
| `to` / `x2,y2` | 终点；`hover` 省略时用 `x,y` |
| `via` | 途经点数组 `[{x,y}, ...]`，用于折线/曲线轨迹 |
| `durationMs` | 轨迹时长，默认 300；采样约 16ms 一步（上限 120 步） |
| `paced` | `false`（默认）一次性同步注入，确定但不可见过程；`true` 用 16ms 定时器实时播放，HTTP 立即返回 |

`paced:true` 时用 `/v1/state` 的 `pointerPath` 观察进度：

```json
{"running":true,"device":"mouse","durationMs":600,"index":12,"count":38,"pressed":false,"progress":0.31}
```

`/v1/state` 的 `lastPointer` 是轨迹结束后的指针位置。新的指针/手势请求会立即取消仍在播放的 paced 轨迹。

曲线示例（先上后右下）：

```http
POST /v1/pointer
{"op":"hover","from":{"x":100,"y":500},"via":[{"x":300,"y":200}],"to":{"x":700,"y":450},
 "durationMs":700,"paced":true}
```

> `move` 是单点移动；要「浮过去」请用 `hover`。`drag` 才是按下拖动。

#### 触摸是真正的触摸事件

`device:"touch"` 注入的是 **`QTouchEvent`**（`TouchBegin/TouchUpdate/TouchEnd/TouchCancel`），不是「鼠标 + 标记」：

| 设备 | 注入的事件 |
|---|---|
| `touch` | 真正的 `QTouchEvent`，单指、可跨请求组成序列 |
| `mouse` | `QMouseEvent` |
| `pen` | 目前仍走 `QMouseEvent`（尚未注入 `QTabletEvent`） |

所以触摸可以命中依赖触摸语义的控件；不支持触摸的控件由 Qt 自行合成为鼠标事件，行为与真机一致。

未收尾的序列可以取消：

```http
POST /v1/pointer
{"op":"cancel","x":500,"y":300,"device":"touch"}
```

`cancel` 对触摸发 `TouchCancel`，对鼠标发释放。

#### 半行为：只按下 / 只抬起

接口同时支持「整段行为」和「半段行为」，两者是同一套底层事件：

| 整段（语法糖） | 等价半段序列 |
|---|---|
| `{"op":"tap"}` | `down` → `up` |
| `{"op":"drag"}` | `down` → `move`… → `up` |
| `{"op":"longpress"}` | `down` → 等待 ≥500ms → `up` |
| `{"key":"M","phase":"tap"}` | `{"phase":"press"}` → `{"phase":"release"}` |

半段之间**状态跨请求保持**：按下的指针、长按进度、双击计时、拖动起点都留在应用里。

只按下（后续才抬起）：

```http
POST /v1/pointer
{"op":"down","x":500,"y":300,"device":"mouse"}
```

```http
# 若干秒后，另一个请求
POST /v1/pointer
{"op":"up","x":500,"y":300,"device":"mouse"}
```

手动按住不放（长按 / 按住加速）：

```http
{"op":"down","x":500,"y":300}     # t=0
# t=550ms 起进入长按状态（可轮询 /v1/state 的 cursor.longPressProgress）
{"op":"up","x":500,"y":300}       # t=900ms
```

手动拖动（自己控制节奏）：

```http
{"op":"down","x":200,"y":300}
{"op":"move","x":300,"y":300}
{"op":"move","x":500,"y":300}
{"op":"up","x":500,"y":300}
```

键盘同理：

```http
{"key":"Shift","phase":"press"}   # 按住 Shift
{"key":"O","phase":"tap"}         # 期间按 O
{"key":"Shift","phase":"release"}
```

约束：

| 项 | 要求 |
|---|---|
| 同一 `window` | 半段序列必须在同一窗口内完成，否则配对失效 |
| 必须收尾 | 开始 `down` 后要发 `up`；Agent 异常退出前尽量 `up`，否则 QML 会保持按下态 |
| `paced` 轨迹 | 不可拆分；新的指针/手势请求会取消它 |
| 按键动作时机 | 与真实键盘一致：动作在 `press` 触发，`release` 只结束状态 |
| 设备一致性 | 同一序列使用同一 `device`（`mouse`/`touch`/`pen`），不要中途混用 |

实测（带媒体）：

| 序列 | 结果 |
|---|---|
| `down`，等 750ms | `speed=2`（QML 长按加速），`cursor.pressed=true` |
| 再发 `up` | `speed=1`，`pressed=false` |
| `down` → `move` → `move` → `up` | 进度跳到 4433ms（手动拖动） |
| `down`/`up` ×2（4 个请求） | 双击生效，`playing` 切换 |

### 5.4 手势：`POST /v1/gesture`

```http
POST /v1/gesture
{"type":"tap","target":{"scope":"video"}}
```

支持：

| type | 说明 |
|---|---|
| `tap` | 单击，立即派发，不等双击窗口 |
| `doubletap` | 双击 |
| `longpress` | 长按（默认触摸设备，触发 `LongPress/Secondary`） |
| `hover` / `glide` | 悬停轨迹（不按下）；仅 `mouse`/`pen`，`touch` 返回 `400` |
| `drag` | 按下并沿轨迹拖到 `to`，支持 `via` / `paced` |
| `swipe` | 同 `drag`，语义化命名 |
| `wheel` | 滚轮，`dx/dy` 为 notch |
| `pinch` | 暂未实现，返回 `501` |

`hover` / `drag` / `swipe` 同样支持 `from`、`to`、`via`、`durationMs`、`paced`，语义与 `/v1/pointer` 一致。触摸设备只能 `drag`。

**`/v1/gesture` 默认 `device:"touch"`**（注入真正的 `QTouchEvent`）；`hover` 例外，默认 `mouse`（触摸没有悬停）。需要鼠标轨迹时显式传 `"device":"mouse"`。

`longpress` 是**异步**的：请求立即返回 `pointerPath.running=true`，约 550–700ms 后 UI 才判定为长按，再用 `/v1/state` 观察 `player.speed` 或 `pointerPath`。不要把它当成「立即发生的动作」。

`target` 可以是：

```json
{"scope":"video"}
{"x":500,"y":300,"window":"main"}
{"window":"options"}
```

`durationMs` 用于 `drag/swipe`，默认 300。

### 5.5 滚轮：`POST /v1/wheel`

```http
POST /v1/wheel
{"x":500,"y":300,"dy":1}
```

`dx/dy` 单位为 notch；1 ≈ 120 角度单位。

### 5.6 手柄：`POST /v1/gamepad`

```http
POST /v1/gamepad
{"button":"south","phase":"press"}
```

支持 `south/east/west/north`、`leftbumper/rightbumper`、`back/start/guide`、`dpadup/dpaddown/dpadleft/dpadright`。

手柄是应用级输入，不需要 `window`。摇杆轴暂未实现，返回 `501`。

### 5.7 文本：`POST /v1/text`

```http
POST /v1/text
{"text":"hello","submit":true}
```

向当前焦点控件提交文本；`submit:true` 会再发一个 Enter。复杂 IME 输入为 best-effort，优先在启动参数/设置文件里准备数据。

### 5.9 打开媒体：`POST /v1/open`

走**和界面完全相同**的入口（`fileDialog.onAccepted → AppController::openUrl`），
因此可以用来验证"从界面打开文件能不能播"，不需要操作系统文件对话框：

```http
POST /v1/open
{"path":"D:/videos/movie.mkv"}
```

`path` 可以是本地路径或带 `://` 的 URL；返回 `{"ok":true,"url":"file:///..."}`。
打开是异步的，随后用 `/v1/state` 轮询 `hasMedia` / `positionMs` 判断是否真的播出画面。

### 5.8 回放：`POST /v1/batch`

用于确定性测试，**使用虚拟时钟，不 sleep**：

```http
POST /v1/batch
{
  "mode":"replay",
  "steps":[
    {"t":0,  "dev":"Touch","phase":"Press","x":500,"y":300},
    {"t":620,"dev":"Touch","phase":"Move","x":501,"y":301},
    {"t":700,"dev":"Touch","phase":"Release","x":501,"y":301}
  ]
}
```

返回：

```json
{"ok":true,"mode":"replay","trace":["Ui.ContextMenu"],"action":"Ui.ContextMenu","elapsedVirtualMs":700}
```

- `dev`：`Keyboard` / `Mouse` / `Touch` / `Pen` / `Gamepad`
- `phase`：`Press` / `Move` / `Release`
- `t`：虚拟时间（ms）；事件之间会自动推进手势时钟
- `realtime` 模式会阻塞 UI，返回 `501`，请用 `replay`
- 结尾会自动 `flushPendingGesture()`

---

## 6. 截图：只用窗口内截图（重要）

> **禁止使用桌面全局截图。**
>
> 不要用 Windows `CopyFromScreen` / Python `ImageGrab.grab()` / macOS `screencapture` / Linux `import -window root` / `scrot` 等桌面级截图。
> 这些截图会被其他窗口、终端、弹窗覆盖，Agent 看到的内容不可信，容易误判 UI 状态。

**正确做法：使用进程内窗口截图接口。**

```http
GET /v1/screenshot
Authorization: Bearer <token>
```

```bash
curl -s -H "Authorization: Bearer $TOKEN" \
  -o main.png \
  http://127.0.0.1:7099/v1/screenshot
```

```powershell
Invoke-WebRequest -Uri "$Base/v1/screenshot" -Headers $H -OutFile main.png
```

特性：

- 实现是 `QQuickWindow::grabWindow()`，只抓目标窗口的 Qt 场景；
- **不会被其他窗口遮挡**；
- 包含 QML UI、控件、对话框和远程虚拟光标；
- 默认抓主窗口；指定窗口：

```http
GET /v1/screenshot?window=options
```

注意：

- 只对**可见窗口**有意义；隐藏窗口可能得到黑图。
- 原生视频子窗口 / GPU surface 可能不在 Qt 场景截图中；验证视频内容请用 `/v1/state` 的 `player.state/positionMs/playing`，不要只靠像素。
- 截图是二进制 PNG，不是 JSON；不要用 `Invoke-RestMethod`，用 `Invoke-WebRequest -OutFile` 或 `curl -o`。
- 截图接口同样需要 token。

---

## 7. 多窗口

- `GET /v1/windows` 返回 `main`、`options`、`window-N`。
- 除 `gamepad`（应用级）外，输入接口用 `"window":"options"` 选择目标窗口。
- 截图用 `GET /v1/screenshot?window=options`。
- 每个窗口有独立的虚拟光标；主窗口走完整 `InputRouter`，其他窗口的合成事件交给该窗口 QML 控件。
- 已实现 `OptionsDialog` 的 `objectName = "options"`。

已知边界：

- 选项窗口里的 QML `Shortcut`（如 Esc）和原生窗口边框按钮不一定能被合成事件触发。
- QML 按钮、输入框、列表等普通控件可以。
- 原生窗口边框拖拽/缩放属于 OS 行为，应用层锁无法拦截内容区之外的边框操作。

---

## 8. 错误码

| HTTP | `error.code` | 含义 |
|---|---|---|
| 400 | `invalid_json` / `missing_action` / `unknown_key` / `unknown_gesture` | 请求参数错误 |
| 401 | `unauthorized` | 缺少/错误 Bearer token |
| 403 | `forbidden` | Host/Origin 校验失败 |
| 404 | `not_found` / `window_not_found` / `unknown_action` | 接口/窗口/动作不存在 |
| 409 | `lock_conflict` / `unlock_denied` | 锁 owner 冲突 |
| 413 | `payload_too_large` | 请求体超过 64KB |
| 429 | `rate_limited` | 请求过于频繁 |
| 500 | `no_control` / `no_window` | 内部状态缺失 |
| 501 | `not_implemented` | pinch / 手柄轴 / realtime batch 等未实现 |

统一响应：

```json
{"ok":false,"status":400,"error":{"code":"...","message":"..."}}
```

---

## 9. 典型脚本

### 9.1 PowerShell

```powershell
$Base  = "http://127.0.0.1:7099"
$Token = "<token>"
$H = @{ Authorization = "Bearer $Token"; "Content-Type" = "application/json" }

# 1. 健康检查
Invoke-RestMethod "$Base/v1/health"

# 2. 观察
$state = Invoke-RestMethod "$Base/v1/state" -Headers $H
$state.player | ConvertTo-Json
$state.scopes | ConvertTo-Json

# 3. 加锁（推荐显式）
Invoke-RestMethod -Method Post "$Base/v1/control/lock" -Headers $H `
  -Body '{"owner":"agent","leaseMs":60000}'

# 4. 语义动作
Invoke-RestMethod -Method Post "$Base/v1/action" -Headers $H `
  -Body '{"action":"Playback.Toggle"}'

# 5. 手势
Invoke-RestMethod -Method Post "$Base/v1/gesture" -Headers $H `
  -Body '{"type":"tap","target":{"scope":"video"}}'

# 6. 窗口内截图（不要用桌面全局截图）
Invoke-WebRequest "$Base/v1/screenshot" -Headers $H -OutFile main.png

# 7. 解锁
Invoke-RestMethod -Method Post "$Base/v1/control/unlock" -Headers $H `
  -Body '{"owner":"agent"}'
```

### 9.2 curl

```bash
BASE=http://127.0.0.1:7099
TOKEN=<token>

curl -s -H "Authorization: Bearer $TOKEN" "$BASE/v1/state" | jq .

curl -s -X POST \
  -H "Authorization: Bearer $TOKEN" \
  -H "Content-Type: application/json" \
  -d '{"owner":"agent","leaseMs":60000}' \
  "$BASE/v1/control/lock"

curl -s -X POST \
  -H "Authorization: Bearer $TOKEN" \
  -H "Content-Type: application/json" \
  -d '{"action":"Playback.Toggle"}' \
  "$BASE/v1/action"

curl -s -H "Authorization: Bearer $TOKEN" \
  -o main.png "$BASE/v1/screenshot"

curl -s -X POST \
  -H "Authorization: Bearer $TOKEN" \
  -H "Content-Type: application/json" \
  -d '{"owner":"agent"}' \
  "$BASE/v1/control/unlock"
```

---

## 10. Agent 检查清单

- [ ] 用 `GET /v1/health` 确认服务、token、PID。
- [ ] 用 `GET /v1/state` / `/v1/windows` / `/v1/scopes` 获取当前 UI，不硬编码坐标。
- [ ] 优先 `/v1/action`，其次 `/v1/gesture`，最后 `/v1/pointer`。
- [ ] 需要「按住」「半按」「自己控制节奏的拖动」时，用 `down`/`move`/`up` 分次发送，并确保最后一定 `up`。
- [ ] 显式 `/v1/control/lock`，owner/lease 写清楚。
- [ ] 长任务按时 `/v1/control/heartbeat`。
- [ ] 截图只用 `GET /v1/screenshot`（可 `?window=`），**不要用桌面全局截图**。
- [ ] 结束后 `/v1/control/unlock`。
- [ ] 不要把 token 写进 URL、日志、截图或仓库。
- [ ] 看到 `swallowedEvents` 增长且 `pointerPos` 不变，才说明系统输入确实被挡。

---

## 11. 已知限制

| 限制 | 说明 |
|---|---|
| 触摸悬停 | 触摸没有 hover，`op:"hover"` 返回 `400 no_hover_for_touch`；用 `drag` |
| 多指 touch | 只注入单指（pointId 固定），双指/缩放手势暂不可用 |
| 笔 | `device:"pen"` 目前是鼠标事件，不是 `QTabletEvent`，无压感/倾斜 |
| 多指 pinch | 未实现，`/v1/gesture` 返回 `501` |
| 手柄摇杆轴 | 未实现，`/v1/gamepad` 返回 `501` |
| 文本 IME | `POST /v1/text` 为 best-effort；复杂候选词/组合输入不保证 |
| QML Shortcut | 选项窗口的 `Shortcut`（如 Esc）不一定被合成事件触发 |
| 原生窗口边框 | 拖拽/缩放属于 OS 行为，不在应用层锁的拦截范围 |
| 原生视频 surface | 可能不出现在 Qt `grabWindow` 截图中；用播放状态判断 |
| 直接打开媒体 | 用 `POST /v1/open`（走界面同一入口）；启动参数也可直接传媒体路径 |
| 桌面全局截图 | **禁止使用**；会被其他窗口覆盖，结果不可信 |

---

## 12. 接口速查表

| 方法 | 路径 | 作用 |
|---|---|---|
| GET | `/v1/health` | 存活、PID、锁状态（免 token） |
| GET | `/v1/state` | 播放/UI/窗口/作用域/设备/光标 |
| GET | `/v1/windows` | 窗口列表 |
| GET | `/v1/scopes` | 可寻址区域 |
| GET | `/v1/catalog` | 动作/键/手势/设备 |
| GET | `/v1/control` | 锁状态 + 吞事件诊断 |
| GET | `/v1/screenshot[?window=id]` | 窗口内 PNG（唯一推荐截图方式） |
| POST | `/v1/control/lock` | 加锁 |
| POST | `/v1/control/unlock` | 解锁 |
| POST | `/v1/control/heartbeat` | 续租 |
| POST | `/v1/open` | 打开媒体（等同界面选中文件） |
| POST | `/v1/action` | 语义动作 |
| POST | `/v1/key` | 键盘 |
| POST | `/v1/pointer` | 原始指针 |
| POST | `/v1/wheel` | 滚轮 |
| POST | `/v1/gamepad` | 手柄按键 |
| POST | `/v1/gesture` | 语义手势 |
| POST | `/v1/text` | 焦点文本 |
| POST | `/v1/batch` | 虚拟时钟回放 |

