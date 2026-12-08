# cpAnyPlayer

跨 Windows / Android / Linux 的视频播放器。
核心命题：**交互面必须一致，效果面允许分叉。**

- 交互面（输入、文本、焦点、反馈）由 **Qt 6 / QML** 统一；
- 效果面（解码、渲染、音频输出）由自研 **NativePipeline**（FFmpeg + libplacebo/Vulkan）统一，
  三平台共用同一套算法，平台差异只留在几十行的导入垫片里；
- 业务代码不出现任何平台判断。

设计文档见 [`doc/`](doc/README.md)，其中
[`doc/13-design-review.md`](doc/13-design-review.md) 是设计冲突评审报告。

## 当前状态（v0.1 / Windows）

| 能力 | 状态 |
|---|---|
| 本地文件播放（FFmpeg 解码 + libplacebo/Vulkan 渲染） | ✅ |
| 硬解（D3D11VA / MediaCodec / VAAPI） | ✅ 自动，失败回落软解 |
| GPU 零拷贝（Windows：Qt 场景纹理由 D3D11 共享纹理承载） | ✅ |
| **现代 MPC-HC 深色界面**（无菜单栏/状态栏、图标工具栏） | ✅ |
| 无系统窗口外壳（自绘标题栏、拖动/缩放/最大化） | ✅ |
| 高分屏（PerMonitorV2、125%–200% 分数缩放） | ✅ |
| 右侧可扩展面板（播放列表容器） | ✅ |
| 画面滤镜（上/下采样、锐化、去色带、色调映射…） | ✅ |
| **HDR10 直通**（`QSG_RHI_HDR=scrgb`，libplacebo 输出 PQ/BT.2020） | ✅ 实测 `pq\|bt.2020` |
| **字幕**（libass：完整 ASS 样式/动画、内嵌字体、明文样式可调） | ✅ 独立叠加层，在 VK 滤镜之后合成 |
| 字幕超采样（`subtitles/renderScale`，默认 2×） | ✅ |
| 播放/暂停/进度/音量/静音/倍速 | ✅ |
| 记忆每个文件的播放位置 | ✅ |
| 键盘快捷键 + ActionMap + 上下文栈 | ✅ |
| 组件级输入作用域（每个控件管理自己的左键/右键/滚轮） | ✅ |
| 鼠标、触摸（长按=右键）、滚轮 | ✅ |
| 手柄（SDL3） | ✅ 可选编译（`-WithSDL3 $true`，已验证） |
| 文本输入（IME） | ✅ 使用 Qt 控件 |
| 拖放文件播放 | ✅ |
| 无可用解码器时启动（Null 后端） | ✅ |
| Android APK（NativePipeline 代码路径已就绪） | ⏳ 待真机验证 |

## 快速开始

```powershell
# 1. 安装依赖（Qt 6.8.3 + FFmpeg/libplacebo + libass 全套）
pwsh .\scripts\bootstrap.ps1

# 需要手柄时（SDL3）
pwsh .\scripts\bootstrap.ps1 -WithSDL3

# 2. 配置 + 构建 + 测试 + 平台检查
pwsh .\scripts\build.ps1 -Config Debug

# 带手柄
pwsh .\scripts\build.ps1 -Config Debug -WithSDL3 $true

# 3. 运行
$env:PATH = "D:\Tools\Qt\6.8.3\msvc2022_64\bin;" + $env:PATH
.\build\cpap_app.exe

# 或直接打开一个文件（冒烟测试）
.\build\cpap_app.exe .\samples\sample.mp4
```

### Android（无需 Android Studio）

```powershell
# 1. 一次性安装命令行工具链（JDK/SDK/NDK/Gradle/Qt Android kit）
pwsh .\scripts\bootstrap-android.ps1 -Abi x86_64

# 2. 构建 Debug APK（可直接安装）
pwsh .\scripts\build-android.ps1 -Abi x86_64

# 3. 连接设备/虚拟机后安装并启动
adb connect <VM_IP>:<PORT>
pwsh .\scripts\build-android.ps1 -Abi x86_64 -Install
```

详见 [doc/16-android.md](doc/16-android.md)。Android 走与 Windows 相同的 NativePipeline
（FFmpeg 解码 + libplacebo/Vulkan 渲染，结果作为场景纹理交给 Qt）；真机适配与验证仍在进行。

也可以手动：

```powershell
cmake -S . -B build -G Ninja `
  -DCMAKE_BUILD_TYPE=Debug `
  -DCMAKE_PREFIX_PATH=D:/Tools/Qt/6.8.3/msvc2022_64
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## 默认操作

| 操作 | 键盘 | 鼠标 / 触摸 | 手柄 |
|---|---|---|---|
| 播放/暂停 | Space / K | **左键单击** | A |
| 快进/快退 5s | ← / → | 拖进度条 | 十字键 |
| 快进/快退 30s | Ctrl+← / → | — | LB / RB |
| 音量 | ↑ / ↓ | 滚轮 / 音量滑块 | 十字↑↓ |
| 静音 | M | 音量图标 | — |
| 全屏 | F11 / F / Alt+Enter | **左键双击** | Start |
| 上下文菜单 | Shift+F10 | **右键 / 触摸长按** | Y |
| 返回 | Esc | — | B |
| 打开文件 | Ctrl+O | 工具栏文件夹 / 拖放 | — |
| 选项 | Ctrl+, | 工具栏设置 | — |

**左键不再弹菜单**：单击播放/暂停，双击全屏，右键/长按才是菜单。
**绑定表没有平台列**：Android 接上键盘后 Alt+F4 同样生效，Windows 触屏长按同样弹菜单。

## 远程输入（Agent / 自动化）

完整的 Agent 使用指南（接口、锁、坐标、截图规范）见 [doc/19-remote-input-agent-guide.md](doc/19-remote-input-agent-guide.md)。

默认关闭。启动时加 `--remote-input` 才监听，且默认只绑回环地址：

```powershell
# 启动日志会打印 http://127.0.0.1:7099/v1 (token: ...)
.\build\cpap_app.exe --remote-input --remote-token <token> .\samples\sample.mp4

# 指定端口 / 绑定地址（局域网需显式开启并自行评估风险）
.\build\cpap_app.exe --remote-input=7099 --remote-bind=127.0.0.1 --remote-token <token>
```

除 `/v1/health` 外，所有请求都需要 `Authorization: Bearer <token>`。

| 接口 | 说明 |
|---|---|
| `GET /v1/health` | 存活、PID、锁状态 |
| `GET /v1/state` | 播放 / UI / 窗口 / 作用域 / 设备 / 光标状态 |
| `GET /v1/windows` | 窗口列表（`main`、`options`…） |
| `GET /v1/scopes` | 可寻址的 `InputScope` |
| `GET /v1/catalog` | 动作、键、手势、设备名 |
| `POST /v1/action` | 语义动作，如 `{"action":"Playback.Toggle"}` |
| `POST /v1/key` | 键盘，如 `{"key":"Space","phase":"tap"}` |
| `POST /v1/pointer` | 指针；`device:"touch"` 注入真正的 `QTouchEvent`；支持整段/半段、`hover` 悬停轨迹、`via` 折线、`paced` 实时播放 |
| `POST /v1/wheel` | 滚轮 |
| `POST /v1/gamepad` | 手柄按键 |
| `POST /v1/gesture` | `tap / doubletap / longpress / hover / drag / swipe / wheel`，默认按触屏注入 |
| `POST /v1/batch` | 虚拟时钟回放（不 sleep，适合确定性测试） |
| `POST /v1/text` | 向焦点控件提交文本，可带 `submit: true` |
| `GET /v1/screenshot` | 主窗口 PNG（含 Qt 场景与虚拟光标） |
| `POST /v1/control/lock` | 加锁：吞掉系统键鼠/触摸，只接受 HTTP |
| `POST /v1/control/unlock` | 解锁 |
| `POST /v1/control/heartbeat` | 续租锁（配合 `leaseMs`） |

```powershell
$h = @{ Authorization = "Bearer <token>"; "Content-Type" = "application/json" }
Invoke-RestMethod -Method Post -Uri http://127.0.0.1:7099/v1/control/lock `
  -Headers $h -Body '{"owner":"agent","leaseMs":60000}'
Invoke-RestMethod -Method Post -Uri http://127.0.0.1:7099/v1/gesture `
  -Headers $h -Body '{"type":"tap","target":{"scope":"video"}}'
Invoke-RestMethod -Method Post -Uri http://127.0.0.1:7099/v1/control/unlock `
  -Headers $h -Body '{"owner":"agent"}'
```

- 首次输入（`action/key/pointer/gesture/batch/text`）会自动加锁，避免远程操作时被真实鼠标/键盘打断；如不希望加锁，在该请求体加 `"lock": false`。
- 加锁时窗口标题显示「远程控制中」；系统键盘长按 **ESC 1.5s** 可强制解锁。
- 诊断：`GET /v1/control` 的 `swallowedEvents` / `lastBlockedType` 可确认系统输入是否真的被应用层吞掉；`/v1/state` 的 `pointerPos` 可观察原生鼠标是否仍进入应用。
- 远程鼠标为实心光标，触摸/笔为空心光标，长按显示空心进度弧；光标只作视觉提示，不接收输入。
- Android 可先 `adb forward tcp:7099 tcp:7099`，再使用同一套接口。
- 安全：默认仅回环、Bearer token、拒绝浏览器 `Origin`/`Host`；请求体上限 64KB。

## 目录

```
src/core      纯 C++ 契约（无 Qt）
src/input     归一化输入、ActionMap、上下文栈、手势
src/player    PlayerService（Qt 门面）
src/pipeline  管线契约 + FFmpeg 解码 + libplacebo/Vulkan 渲染 + libass 字幕 + 平台垫片
src/backend   native（唯一后端）/ null（演示兜底）
src/app       入口与 AppController
src/ui/qml    QML 界面（唯一的 UI 层）
doc/          设计文档
tests/        单元测试（无 Qt 依赖）
scripts/      依赖安装、构建、平台判断检查
```

## 许可

LGPL-2.1-or-later。第三方组件：
Qt 6（LGPLv3，动态链接）、FFmpeg（LGPL-2.1+，动态链接）、libplacebo（LGPL-2.1+，动态链接）、
libass（ISC）、FreeType（FTL）、HarfBuzz（MIT）、FriBidi（LGPL-2.1+）、SDL3（zlib，可选）。
