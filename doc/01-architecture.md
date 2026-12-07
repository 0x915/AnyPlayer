# 01 · 总体架构

## 1. 分层

```
┌─────────────────────────────────────────────────────────────┐
│ L4  UI（QML）                                                │
│     Screens / Components / Theme                             │
│     只做两件事：渲染 PlayerStatus、发出 PlayerCommand         │
├─────────────────────────────────────────────────────────────┤
│ L3  交互（C++ / Qt）                                          │
│     InputRouter · ActionMap · ContextStack · FocusModel       │
│     PlayerService（QObject 门面，把命令/状态变成 Qt 信号）      │
├─────────────────────────────────────────────────────────────┤
│ L2  效果契约（纯 C++，无 Qt 类型）                             │
│     IPlayerBackend · IStatusSink · MediaInfo · PlayerStatus   │
│     （管线侧：IDecoder / IVideoRenderer / IVideoSink / IAudioSink）│
│     IGamepadSource                                            │
├─────────────────────────────────────────────────────────────┤
│ L1  后端适配（允许平台代码）                                   │
│     backend/native/   FFmpeg 解码 + libplacebo/Vulkan 渲染     │
│     pipeline/         管线契约与实现（含 libass 字幕与平台垫片）│
│     backend/null/     无依赖的演示后端                         │
│     input/sdl3/       手柄                                    │
│     platform/         平台类（Win32/DWM/DXGI、Android JNI/SAF、│
│                       系统路径、视频输出项）—— 唯一平台入口     │
├─────────────────────────────────────────────────────────────┤
│ L0  第三方                                                    │
│     Qt 6.8 · FFmpeg · libplacebo · libass · SDL3              │
└─────────────────────────────────────────────────────────────┘
```

**依赖方向只能向下。** L4 不知道 L2 存在，L2 不知道 Qt 存在。

## 2. 模块与目标

| 模块 | 目录 | 语言 | 允许依赖 | 禁止 |
|---|---|---|---|---|
| `cpap_core` | `src/core` | C++20 | 标准库 | Qt、平台 API、第三方库 |
| `cpap_input` | `src/input` | C++20 + Qt | `cpap_core`、QtCore、QtGui | 平台 API |
| `cpap_player` | `src/player` | C++20 + Qt | `cpap_core`、QtCore | UI、QML |
| `cpap_pipeline` | `src/pipeline` | C++20 + Qt Core + FFmpeg/libplacebo/libass | `cpap_core` | UI、QML |
| `cpap_backend_native` | `src/backend/native` | C++20 + Qt | `cpap_core`、`cpap_pipeline`、QtGui/Quick | UI |
| `cpap_backend_null` | `src/backend/null` | C++20 + Qt | `cpap_core`、QtCore | 平台 API |
| `cpap_gamepad_sdl3` | `src/input/sdl3` | C++20 | `cpap_core`、SDL3 | Qt UI |
| `cpap_app` | `src/app` + `src/ui` | C++20 + QML | 全部 | — |

## 3. 数据流

### 3.1 命令流（UI → 效果面）

```
QML 按钮
  → PlayerService::requestTogglePause()      [L3]
    → IPlayerBackend::setPaused(bool)        [L2]
      → NativePlayer::setPaused(paused_)     [L1]
```

### 3.2 状态流（效果面 → UI）

```
解码/播放进度变化（工作线程）
  → pushStatus(PlayerStatus)                 [L1]
    → 投递到 Qt 主线程（queued）
      → IStatusSink::onStatus(PlayerStatus)  [L2]
        → PlayerService 发信号                [L3]
          → QML 属性绑定重绘                  [L4]
```

**规则：状态永远单向流动，UI 不缓存第二份真相。**

### 3.3 输入流（设备 → 意图）

```
原始事件（Qt / SDL3）
  → InputRouter::submit(NormalizedInput)     [L3]
    → ContextStack 取最上层上下文
      → ActionMap 匹配 Binding
        → Intent 派发
          → PlayerService（播放类）
          → ActionBus（界面类：全屏、返回、切页）
```

## 4. 目录结构

```
cpAnyPlayer/
├─ CMakeLists.txt
├─ CMakePresets.json
├─ doc/                         设计文档（本目录）
├─ cmake/
│  ├─ Dependencies.cmake        第三方探测/FetchContent
│  └─ CompilerWarnings.cmake
├─ scripts/
│  ├─ bootstrap.ps1             安装 Qt、FFmpeg/libplacebo、libass、SDL3
│  ├─ fetch-native-deps.ps1     FFmpeg + libplacebo/Vulkan 运行库
│  ├─ build-subtitle-deps.ps1   libass + freetype/harfbuzz/fribidi/libunibreak
│  └─ check-no-platform.ps1     CI：业务代码平台判断检查
├─ src/
│  ├─ main.cpp
│  ├─ core/                     L2：无 Qt 的契约与纯逻辑
│  │  ├─ include/cpap/core/
│  │  │  ├─ player_backend.h
│  │  │  ├─ player_status.h
│  │  │  ├─ media_info.h
│  │  │  ├─ gamepad_source.h
│  │  │  └─ log.h
│  │  └─ src/
│  ├─ input/                    L3：归一化、ActionMap、上下文
│  │  ├─ include/cpap/input/
│  │  │  ├─ input_event.h
│  │  │  ├─ action.h
│  │  │  ├─ action_map.h
│  │  │  ├─ context_stack.h
│  │  │  └─ input_router.h
│  │  └─ src/
│  ├─ pipeline/                 L2 契约 + L1 实现（唯一算法面）
│  │  ├─ include/cpap/pipeline/ 契约头（无平台/第三方头文件）
│  │  ├─ ffmpeg/                解封装 / 解码 / 字幕解码
│  │  ├─ vulkan/                libplacebo 渲染器、VkContext
│  │  ├─ d3d11_context.*        Windows 零拷贝（共用 Qt 的 D3D11 设备）
│  │  ├─ subtitle/              libass 封装与明文样式脚本
│  │  └─ platform/{win32,android,linux}/   系统字体、硬解、音频输出、WSI
│  ├─ player/                   L3：PlayerService
│  │  ├─ include/cpap/player/
│  │  │  └─ player_service.h
│  │  └─ src/
│  ├─ backend/
│  │  ├─ native/                L1：NativePlayer + 场景纹理项
│  │  └─ null/                  L1：演示兜底
│  ├─ input/sdl3/               L1（可选）
│  ├─ app/                      L3/入口
│  │  ├─ app_controller.h
│  │  └─ main.cpp
│  └─ ui/                       L4（QML，资源编译进可执行文件）
│     ├─ icons/                 单色 SVG 图标
│     └─ qml/
│        ├─ Main.qml
│        ├─ components/
│        ├─ dialogs/
│        └─ theme/
└─ tests/
   ├─ test_input.cpp
   └─ CMakeLists.txt
```

## 5. 依赖规则（可自动检查）

| 规则 | 检查方式 |
|---|---|
| R1：`src/core` 不含 `#include <Q...>` | CI grep |
| R2：上层（core / app / remote / input / player / ui / pipeline 共享部分）不含平台宏、系统头文件、系统 API | `scripts/check-no-platform.ps1` 规则 A–D（见 [10](10-build-release.md) §9） |
| R3：QML 不出现 `Qt.platform.os` 与平台专有类型名 | `scripts/check-no-platform.ps1` 规则 A/E |
| R4：只有 `src/platform/**`、`src/backend/**`、`src/pipeline/platform/**`、`src/input/sdl3/**` 可以 include 系统/第三方媒体头文件 | 目录白名单 |
| R5：平台能力只能通过 `cpap::Platform`（`src/platform/platform.h`）调用 | `scripts/check-no-platform.ps1` + 代码评审（[ADR-019](12-adr.md)） |
| R6：`src/ui` 只能通过 `PlayerService` / `ActionMap` 与 C++ 交互 | 代码评审 |

## 6. 线程模型

| 线程 | 归属 | 职责 | 约束 |
|---|---|---|---|
| **UI 线程** | Qt | QML、事件循环、InputRouter、PlayerService | 不做阻塞 IO |
| **解码/音频工作线程** | `NativePlayer` | 解封装、解码、音频输出 | 不直接碰 Qt GUI 对象；状态经 queued 投递 |
| **场景图渲染线程** | Qt | 零拷贝时在绘制内渲染一帧（与 Qt 的 D3D11 设备同线程） | 只经 `renderFrameNow()` 进入播放器 |
| **SDL3 事件轮询** | 主线程（QTimer 8ms） | 手柄事件 | 只 `SDL_PollEvent`，不做 IO |

**禁止：** 在渲染线程创建 `QTimer`/QObject（QObject 有线程亲和性，之后被 GUI 线程销毁会直接崩）；
渲染状态（`renderer_`/`d3d11Ctx_`/`presentTarget_`）一律经 `NativePlayer::renderMutex_` 串行。

## 7. 错误模型

分三级，全部映射到 `PlayerStatus.error`：

| 级别 | 例子 | UI 表现 | 恢复 |
|---|---|---|---|
| `Warning` | 音频设备切换、丢帧 | 状态栏提示 2s | 自动 |
| `Recoverable` | 打不开字幕、无硬解回落软解 | Toast + 详情 | 自动/用户重试 |
| `Fatal` | 文件不存在、解码器缺失 | 全屏错误页 + “返回” | 用户操作 |

错误码用枚举（`ErrorCode`），**不含平台错误字符串**；平台细节放 `detail` 字段仅供日志。

## 8. 与文档的对应

| 层 | 详细文档 |
|---|---|
| L4 | [09-ui-spec.md](09-ui-spec.md) |
| L3 输入 | [02](02-interaction-model.md)、[03](03-input-adapters.md)、[05](05-actions-and-bindings.md) |
| L3 门面 | [08-state-contract.md](08-state-contract.md) |
| L2/L1 视频 | [06-video-effect.md](06-video-effect.md) |
| L2/L1 音频 | [07-audio-effect.md](07-audio-effect.md) |
| 文本 | [04-text-input.md](04-text-input.md) |
