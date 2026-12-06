# 17 · 管线架构（NativePipeline：FFmpeg + libplacebo/Vulkan）

> 目标分支：`agent-ffmpeg`（`agent` 分支保留了完整的 libmpv 实现作为历史参照；本分支已**彻底移除** libmpv 后端与依赖）
>
> 一句话：**算法面唯一（libplacebo on Vulkan），解码面可换（FFmpeg hwaccel），呈现面分两条路（场景纹理 / 原生交换链），UI 永远是一套。**

## 1. 不可违反的八条约束

| # | 约束 | 含义与验收 |
|---|---|---|
| C1 | **Windows / Android 跨平台可用** | 每个阶段结束时两端都必须能构建、能播放；不允许"只在 Windows 上能跑"的阶段提交 |
| C2 | **共享 VK 画面滤镜** | 缩放/色度/去色带/抖动/锐化/色调映射/HDR 元数据全部只在 libplacebo 里实现一次，三平台同一套参数 |
| C3 | **交互 UI 一致** | 只有一套 QML；`VideoSurface` 是唯一按能力选实现的槽位，几何恒定；能力差异只允许影响"浮层用什么载体绘制" |
| C4 | **平台专有代码独立** | 所有平台 API 只允许出现在 `src/platform/**` 与 `src/pipeline/platform/<os>/**`；其余目录禁止 `#ifdef _WIN32 / Q_OS_ANDROID / __linux__` |
| C5 | **跨平台触屏 + 键鼠** | 输入统一走 `InputRouter`（归一化事件 + 作用域 + 绑定），平台适配层只做原生事件 → 归一化事件的翻译 |
| C6 | **HDR 视频直通输出** | 源 HDR 元数据（HDR10 / DV RPU）不经过 SDR 中间态；输出交换链按 `scrgb` / `hdr10` 协商，不支持时明确回落并在 UI 提示 |
| C7 | **高规格音频输出** | float32 / 多声道 / 高采样率 / 独占模式 / 位流直通（AC3、E-AC3、TrueHD、DTS、DTS-HD） |
| C8 | **视频输出与 UI 输出叠加** | 播放器界面（进度条、控制栏、预览、OSD）可以浮在画面之上，不需要给视频预留独占区域 |

> C1~C8 与 `doc/README.md` 的三条规则一致：业务代码不认平台、交互面走框架、两者只通过平台无关契约通信。本文把"效果面"的契约具体化。

## 2. 从 mpv 借什么

mpv 本身是个跨平台缝合怪，它的分层方式正是我们需要的形状。只借结构，不借实现：

| mpv | 我们的对应物 | 说明 |
|---|---|---|
| `player/`（playloop、demux、dec_video、dec_audio、filters） | `MediaPipeline` | 时钟、音画同步、seek 状态机 |
| `video/out/vo_*`（vo 抽象） | `IVideoSink` + `IVideoRenderer` | vo 抽象 = 呈现，gpu 渲染器 = 算法 |
| `video/out/gpu/` + `gpu-next`（libplacebo） | `PlaceboVkRenderer` | **只保留一个实现**，不做 gl/d3d11 等多后端 |
| `video/out/gpu/ra_*`（渲染 API 抽象） | 直接在 Vulkan 上写 | 我们锁定 Vulkan，不需要 ra 层（mpv 保留它是为了多 API） |
| `--gpu-api` / `--gpu-context` 分离 | `RendererKind`(固定 Vulkan) / 平台 context | context 才是平台相关部分 |
| `audio/out/ao_*` | `IAudioSink` | WASAPI / AAudio / PipeWire 三个实现 |
| `osdep/` | `src/platform/` + `src/pipeline/platform/` | 平台代码唯一出口 |
| `input/`（input.conf → command） | `src/input/`（Intent → Action → 绑定） | 已有，且更严格（作用域栈） |
| `options/m_option`（属性系统） | `RenderSettings` 结构体 | 拒绝"字符串属性"作为算法入口 |

**不借鉴的部分**：mpv 的 `vo=wid` 原生子窗口路线（那正是"UI 盖不住视频"的根源）、事件循环与命令系统（我们用 Qt）。

## 3. 分层

```
┌──────────────────────────────────────────────────────────────┐
│ QML UI（三平台同一套，零后端感知）                                │
│ Main.qml / MpcSeekBar / MpcControlBar / OptionsPanel / 浮层    │
└───────────────▲──────────────────────────────────────────────┘
                │ 只依赖 PlayerService（命令/状态）+ VideoSurface 矩形
┌───────────────┴──────────────────────────────────────────────┐
│ PlayerService（cpap_player） 语义层：播放/进度/轨道/章节/缩略图  │
└───────────────▲──────────────────────────────────────────────┘
                │ IPlayerBackend（可替换引擎）
┌───────────────┴──────────────────────────────────────────────┐
│ IPlayerBackend 实现                                           │
│  └ NativePipeline（当前唯一后端）：FFmpeg + libplacebo/Vulkan  │
└───────────────▲──────────────────────────────────────────────┘
                │ pipeline 契约（src/pipeline/include/cpap/pipeline）
┌───────────────┴──────────────────────────────────────────────┐
│ MediaPipeline                                                 │
│  IDemuxer(FFmpeg) → IDecoder(FFmpeg hwaccel)                   │
│       → IFrameBridge（平台垫片）→ IVideoRenderer(libplacebo/VK)  │
│       → IVideoSink（SceneTexture | NativeSurface）              │
│  音频：IAudioSink（WASAPI | AAudio | PipeWire）+ 音频时钟        │
└──────────────────────────────────────────────────────────────┘
```

依赖规则（由 `scripts/check-no-platform.ps1` 与代码评审共同保证）：

- `src/pipeline/include/**`：只依赖 Qt Core 的基础类型；**不得**出现 Vulkan/FFmpeg/平台头文件。
- `src/pipeline/vulkan/**`：可依赖 Vulkan + libplacebo；**不得**出现平台 API。
- `src/pipeline/platform/**`：允许平台 API，必须是实现 `IFrameBridge` / `IAudioSink` 的最小垫片。
- `src/ui/**`：不得依赖 pipeline 具体实现，只能读 `VideoCaps`。
- `src/player/**`：不得依赖 Vulkan / FFmpeg / 平台 API。

## 4. 目录规划

```
src/
├─ pipeline/
│  ├─ include/cpap/pipeline/        # 契约（已落地，纯头文件）
│  │  ├─ video_caps.h               # VideoCaps / DecoderKind / RendererKind / SinkKind
│  │  ├─ video_frame.h              # DecodedFrame / ColorInfo / AudioFormat
│  │  ├─ decoder.h                  # IDecoder
│  │  ├─ frame_bridge.h             # IFrameBridge（平台垫片接口）
│  │  ├─ video_renderer.h           # IVideoRenderer（唯一实现）
│  │  ├─ video_sink.h               # IVideoSink
│  │  ├─ audio_sink.h               # IAudioSink
│  │  └─ render_settings.h          # RenderSettings / OutputSpec
│  ├─ vulkan/                       # PlaceboVkRenderer、VkContext（跨平台）
│  ├─ ffmpeg/                       # FFmpegDemuxer、FFmpegDecoder
│  └─ platform/
│     ├─ win32/                     # d3d11va→VkImage 垫片、WASAPI sink
│     ├─ android/                   # AHardwareBuffer→VkImage 垫片、AAudio sink
│     └─ linux/                     # dmabuf→VkImage 垫片、PipeWire sink
├─ player/                          # 语义层（不变）
├─ input/                           # 归一化输入（不变）
├─ ui/                              # QML（不变）
└─ platform/                        # 窗口外壳/DWM/工作区（已有）
```

## 5. 契约速查

| 契约 | 关键字段 | 谁填 | 谁读 |
|---|---|---|---|
| `VideoCaps` | `decoder/renderer/sink`、`sceneTexture`、`hdr10/scrgb`、`hdrPassthrough`、`detail` | 后端启动时 | UI（选 sink、显示信息） |
| `DecoderConfig` | `preferHardware`、`maxBitDepth`、`lowLatency` | 后端 | `IDecoder` |
| `DecodedFrame` | `memory` 枚举 + `nativeHandle` + `ColorInfo` + `keepAlive` | 解码器 | 桥接层/渲染器 |
| `RenderSettings` | 缩放/去色带/抖动/锐化/色彩调整/tone mapping | UI 设置 | `IVideoRenderer` |
| `OutputSpec` | 尺寸、位深、`colorSpace`、`sdrWhiteNits` | `IVideoSink`（探测） | 渲染器 |
| `AudioFormat` | 采样率、声道、`sampleFormat`、`bitstream`、`exclusive` | 音频层协商 | `IAudioSink` |

## 6. 视频管线

### 6.1 解码：一份代码 + 一次探测

`FFmpegDecoder::open()` 内部的优先级（三平台同构）：

```text
1) 平台首选 hwaccel             → 需要 IFrameBridge 垫片
     Windows: d3d11va   Android: mediacodec   Linux: vaapi
2) AV_HWDEVICE_TYPE_NONE        → 软件解码（兜底，保证永远能播）
```

**解码不使用 Vulkan**：Vulkan 只承担画面算法（libplacebo）。实测 FFmpeg 8.1 的
`AV_HWDEVICE_TYPE_VULKAN` 会直接访问违例，且它把「解码硬件」和「滤镜硬件」耦合在
一起，违背 C4（平台接口独立）。硬件帧一律来自平台 hwaccel，再由垫片变成 `VkImage`。

| 平台 | 硬件帧来源 | 垫片 | Vulkan 扩展 | 规模 |
|---|---|---|---|---|
| Windows | `ID3D11Texture2D` | `platform/win32/d3d11_bridge.cpp` | `VK_KHR_external_memory_win32` | ~60 行 |
| Android | `AHardwareBuffer` | `platform/android/ahb_bridge.cpp` | `VK_ANDROID_external_memory_android_hardware_buffer` | ~80 行 |
| Linux | dmabuf fd + modifier | `platform/linux/dmabuf_bridge.cpp` | `VK_EXT_external_memory_dma_buf` + `VK_EXT_image_drm_format_modifier` | ~70 行 |
| 通用 | CPU 平面 | `vulkan/cpu_upload.cpp` | — | ~40 行 |

垫片只做「外部内存 → `VkImage` → `pl_tex`」，**不含像素处理**，因此不违反 C2。

### 6.2 渲染：libplacebo on Vulkan（唯一算法实现）

`RenderSettings` ↔ libplacebo 映射（UI 选项的含义保持不变）：

| UI 选项（现有 `video/*`） | libplacebo |
|---|---|
| `scale` / `dscale` / `cscale` / `antiring` | `pl_scale_params`（kernel/tau/antiring） |
| `sigmoid-upscaling` / `correct-downscaling` / `linear-downscaling` | `pl_scale_params` 对应开关 |
| `deband` / `deband-iterations` / `-threshold` / `-grain` | `pl_deband_params` |
| `sharpen` / 自定义 shader | `pl_hook`（`pl_hook_chain`） |
| `dither` | `pl_dither_params`（fruit/ordered/blue noise） |
| `tone-mapping` / `target-trc` / `hdr-compute-peak` | `pl_color_map_params` |
| `gamma` / `contrast` / `brightness` / `saturation` / `hue` | `pl_color_adjustment` |
| `interpolation` | 算法面帧混合（不再依赖引擎的 `tscale`） |
| `deinterlace` | `pl_frame_mix` / 场合并求值 |

要求：
- 同一份 `RenderSettings` 在三平台产生**逐像素可预期**的结果（除显示器差异）；
- 参数变更走 `updateSettings()`，不重建 VkDevice；
- 提供 `outputColorSpace()` 供 UI 显示"实际输出：SDR / HDR10 / scRGB"。

### 6.3 呈现：两条路线，一个接口

**路线 A：场景纹理（默认）**

```
libplacebo 渲染 → VkImage（sink 提供）
   → QRhiTexture（与 Qt 共享 VkDevice）
   → QSGTexture / QSGSimpleTextureNode
   → QML 场景图统一合成 UI 与视频
```
- 与 Qt 共享设备的关键（**已实测通过**，见 `tests/qt_vk_share_test.cpp`）：
  ```cpp
  // 1) 我们建实例（必须开 VK_KHR_surface + 平台 surface 扩展 + swapchain）与设备
  // 2) Qt 采用我们的实例（否则 QQuickRenderControl 会报 "No QVulkanInstance set"）
  QVulkanInstance qvki;
  qvki.setVkInstance(vk.instance());
  qvki.create();
  window->setVulkanInstance(&qvki);
  // 3) Qt 采用我们的设备：QRhi 直接使用我们的队列，不新建 VkDevice
  window->setGraphicsDevice(
      QQuickGraphicsDevice::fromDeviceObjects(vk.physicalDevice(), vk.device(),
                                              vk.graphicsQueueFamily(), 0));
  // 4) libplacebo 复用同一个 VkDevice
  pl_gpu gpu = pl_vulkan_create(log, &(pl_vulkan_params){ .device = vk.device(), ... });
  ```
  - 离屏（`QQuickRenderControl`）必须显式 `setRenderTarget(QQuickRenderTarget::fromVulkanImage(...))`；
    首帧顺序为 `polishItems() → beginFrame() → sync() → render() → endFrame()`，缺一帧全黑。
- HDR：`QSG_RHI_HDR=scrgb|hdr10`（Qt 6.8 `QSGRhiSupport::applySwapChainFormat()`，`isFormatSupported()` 失败会回落 SDR）。

**路线 B：自建交换链（HDR 兜底 / 直通优先）**

Qt 用 `QQuickRenderControl` 把 UI 渲染到一张 `VkImage`，我们的合成 pass 与视频层合成后 present 到自己的 `VkSwapchain`（`VK_COLOR_SPACE_HDR10_ST2084_EXT` / `EXTENDED_SRGB_LINEAR_EXT`），元数据由 `VkHdrMetadataEXT` 设置。

两条路线共用 `IVideoRenderer`，算法零分叉；差别只在"谁 present"。

### 6.4 叠加（C8）

| 场景 | 实现 |
|---|---|
| SDR / HDR，路线 A | 浮层就是 QML 项，Qt 场景图把 UI 与视频纹理一起合成 → 单一交换链、HDR 输出 |
| 路线 B | UI 先渲染成 VkImage，再由 `IVideoRenderer` 作为 overlay 层合成 |
| 兜底（引擎自绘 / 原生表面） | 浮层内容装进"穿透置顶窗"（`Qt.WindowTransparentForInput`），视觉一致、布局代码复用 |

字幕/OSD 统一走 `OverlayLayer`（RGBA8 bitmap）交给算法面，不在平台上各画一套。

### 6.5 字幕：三层结构里的独立一层（libass）

画面栈固定为三层，字幕是中间那一层，**不与 Qt 共享图层**：

| 层 | 由谁画 | 落点 |
|---|---|---|
| ① 视频 | libplacebo（缩放/色度/去色带/抖动/色调映射/色彩调整） | 渲染目标纹理 |
| ② 字幕 | libass → RGBA8 位图 → `pl_overlay`（**视频渲染完之后的单独一趟**） | 同一张纹理，`PL_OVERLAY_COORDS_DST_CROP` |
| ③ UI | Qt 场景图（进度条/控制栏/面板/预览） | 纹理之上 |

**顺序是硬约束**：字幕必须在所有 VK 滤镜之后合成，否则视频的缩放/锐化/去色带/调色会把文字一起处理。
实现上分成两趟 `pl_render_image`：

1. 视频趟：`pl_render_image(image, target, params)` —— 所有滤镜只作用在这里，源帧**不带** overlays；
2. 字幕趟：`pl_render_image(nullptr, target, overlayParams)` —— libplacebo 的"只画叠加层"路径
   （`draw_empty_overlays`），`PL_CLEAR_SKIP` 不清屏，直接把字幕混到已有画面上。

两趟用**两个 `pl_renderer` 实例**，避免参数集来回切换导致缓存抖动。
实测验证：把视频 `saturation` 调到 0（整帧变灰）后，视频区 108807 个灰像素 / 273 个彩色像素，
而字幕仍是纯绿 + 纯橙（14484 / 13841 像素）——滤镜确实碰不到字幕。

为什么字幕必须独立成层、且交给 libplacebo 合成：

- **HDR 正确**：`pl_overlay.color = sRGB` + `pl_color_space` 映射，SDR 字幕在字幕趟里映射到 scRGB/PQ 目标，
  不会像"Qt 层叠加"那样需要额外的 SDR→HDR 分支；
- **对齐免费**：叠加层坐标与视频输出矩形同源，任何宽高比下都不用在 UI 里复刻 letterbox 几何；
- **跨平台零分叉**：Android/Linux 走同一份代码，不需要各平台各写一套字幕合成；
- **几乎零额外开销**：只合成字幕包围盒；libass 报 `detect_change == 0` 时直接复用上次位图，
  纹理按内容版本号（`OverlayLayer.revision`）跳过重传。

实现要点（踩过的坑）：

- `ASS_Image.color` 是 **0xRRGGBBAA**（低字节是不透明度的反值）。按"低字节=R"解会把白色文字解成透明青色。
- 叠加层 `pl_overlay.repr.bits` 必须显式给 `{8,8,0}`，否则 libplacebo 归一化时按 0 位深除法，颜色会算成垃圾。
- **CJK 折行**要同时满足两件事：libass 编译时带 libunibreak，且运行时
  `ass_track_set_feature(track, ASS_FEATURE_WRAP_UNICODE, 1)`；缺任一条，中文长句不会换行、直接横着溢出画面。
- 事件由解码线程投递、libass 只在渲染线程使用，中间用一个命令队列（字体/轨道/事件/flush）串起来。
- 内嵌字体来自容器：FFmpeg 把 mkv 的字体附件放在 `AVCodecParameter.extradata`（不作为数据包出现），
  取出后 `ass_add_font` 注册；Windows 的系统字体由 libass 的 DirectWrite 提供者枚举，
  Android/Linux 由 `src/pipeline/platform/*/system_fonts.cpp` 列出字体文件再注册。
- 明文轨道（SRT/纯文本）由 `ass_script.cpp` 生成一份带用户样式的 V4+ 头部，再走同一条 ASS 渲染路径，
  所以"调字体/颜色/描边/位置"不会引入第二套渲染代码；ASS/SSA 轨道保持脚本自身样式（与 VSFilter 一致）。

### 6.6 两个独立的"倍数"，别再混为一谈

| 旋钮 | 作用范围 | 默认 | 代价 |
|---|---|---|---|
| `subtitles/renderScale`（`CPAP_SUBTITLE_SCALE`） | **只放大 libass 的画布**：字幕按 N 倍光栅化，再由 GPU 缩小叠进字幕矩形 | 2.0 | 只有字幕包围盒的像素（约 0.19 MP × 4），实测 0.78 s → 1.05 s（每 4 s 播放） |
| `video/renderScale`（`CPAP_RENDER_SCALE`） | **整帧**渲染目标 = 视频分辨率 × N，视频缩放/色调映射/去色带都在这个尺寸上跑 | 1.0 | 整帧像素 ×4，实测 2.06 s → 3.81 s（每 4 s 播放） |

字幕超采样不需要视频跟着放大：`OverlayLayer` 把"位图像素尺寸"（`pixelWidth/Height`）和"显示矩形"
（`width/height` + `x/y`）分开，`pl_overlay_part.src` 用前者、`dst` 用后者，采样缩小由 GPU 在字幕趟里完成。

硬约束（实测）：**渲染目标的尺寸不能跟着窗口大小变**。窗口缩放时重建 Qt 的 `QRhiTexture`
（连同 `pl_d3d11_wrap` 与渲染器缓存）在 D3D11 上会导致访问违例——即使先 `pl_gpu_finish()`
+ `pl_renderer_flush_cache()` + 延迟一帧释放也一样。因此渲染目标尺寸只由"视频分辨率 × 倍数"决定，
与窗口无关；窗口缩放交给 Qt 的贴图变换。
（要做到窗口缩放后仍按显示分辨率渲染，需要改用"自建交换链 + QQuickRenderControl"路线，见 §6.3 路线 B。）

字幕超采样的收益与显示倍率有关：当视频纹理被 Qt **放大**到显示矩形时收益有限（实测边缘梯度 +0.7%，
近白像素 +2.3%）；当整帧按 2x 渲染再被 Qt 缩小时收益明显（+10% / +25%），因为那等于"先放大再缩小"变成
"大图缩小"。要拿到更强的抗锯齿，需要 §6.3 路线 B 让 libplacebo 自己做最后一步缩放。


## 7. 音频管线（C7）

```
FFmpeg 解码 → 重采样（swresample，仅非直通） → IAudioSink → 音频时钟
```

| 平台 | 实现 | 能力 |
|---|---|---|
| Windows | WASAPI（shared / **exclusive**） | float32、多声道、192kHz、AC3/E-AC3/TrueHD/DTS 位流直通 |
| Android | AAudio（或 Oboe） | float32、多声道、48/192kHz、音频焦点、低延迟 |
| Linux | PipeWire（回退 PulseAudio / ALSA） | float32、多声道、直通取决于路由 |

同步：`playedSamples()` 为唯一时钟源；视频以「音频时钟 + 显示刷新」调度；无音频流时退化为系统单调时钟。

> **当前实现状态（agent-ffmpeg）**：Windows 已实现 `IAudioSink`（`src/pipeline/platform/win32/wasapi_sink.cpp`）：float32、多声道、独占优先 / 共享回落；`NativePlayer` 解码音频并用 **音频时钟** 驱动视频（实测 audioMs 与 videoPts 差 ≤ 3ms，缓冲 ~0.15s）。Android(AAudio) / Linux(PipeWire) 待实现（S4/S5）；位流直通（AC3/E-AC3/TrueHD/DTS）尚未接入。
直通协商失败时自动回落 PCM（并在日志与「媒体信息」写明），不允许静音或崩溃。

## 8. 输入与 UI 一致性（C3 / C5）

- 归一化事件（`press/move/release/wheel/key/touch/multi-touch`）→ `Intent` → `Action` → 作用域栈，已有实现（`src/input/**`）继续使用；
- 平台适配层只做翻译：Windows 的鼠标 hover 抖动、Android 的多点触控、Linux 的 Wacom 压感都归一到同一事件模型；
- 触屏与键鼠的**行为矩阵**由 `doc/02-interaction-model.md` 与 `doc/05-actions-and-bindings.md` 定义，后端无关；
- `VideoSurface.qml` 是唯一按 `VideoCaps` 分叉的 QML，且只影响"浮层载体"，不影响布局。

## 9. 能力协商与降级规则

| 情况 | 允许的差异 | 禁止的差异 |
|---|---|---|
| 无硬件解码 | 状态文字显示 "软解"，CPU 更高 | 不得减少控件、改变布局 |
| 不支持 HDR 交换链 | 「媒体信息」显示 "SDR（HDR 不可用）"，画面 tone map | 不得黑屏、不得静默变暗 |
| 只有原生表面 | 浮层改用穿透窗 | 不得隐藏预览/控制栏 |
| 音频直通不支持 | 回落 PCM 并在信息面板标注 | 不得无声 |
| 无预览解码器 | 预览气泡显示"不可用"占位 | 不得卡住进度条交互 |

### 9.1 播放节拍的三条硬规则（卡顿/冻帧的根因记录）

这三条都是"修过一次就再也不能退回去"的实现约束：

1. **解码器绝不丢包**。`avcodec_send_packet()` 返回 `EAGAIN` 时，若
   `avcodec_receive_frame()` 也暂时取不到帧，必须等一小会儿重试，不能丢弃该包：
   丢一个视频包就会让后续帧缺参考帧，HEVC 上表现为
   `Could not find ref with POC …` 并卡住 1~3 秒，随后大量丢帧。
   （`FfmpegDecoder::sendPacket()`）
2. **音频写不能阻塞解码线程**。WASAPI 的环形缓冲满时 `write()` 会阻塞约一个缓冲周期
   （实测 ~80ms/次，占解码线程 60% 的时间），视频解码会被音频喂送拖住。解码线程只
   入队，由独立的音频喂送线程阻塞写入（`NativePlayer::startAudioFeeder()`）。
3. **跳转后必须重建时钟基准并丢掉残留帧**。跳转会重置 demuxer/解码器/音频环，
   但渲染侧可能还握着跳转前那一帧（pts 是旧位置的）。不丢弃它会拿旧 pts 与旧音频基准
   比较 → 画面一直"还没到时间"，表现为跳转后彻底冻住。
   （`NativePlayer::clockRebase_` + seek 分支丢帧）

### 9.2 帧预览的第二路解码（`FrameGrabber`）

进度条缩略图**不共用主播放的解码器/GPU**：`pipeline/ffmpeg/frame_grabber.*` 自带
demuxer + 软解 + swscale，跑在 `PreviewThumbnailer` 的工作线程里，因此悬停取帧不会
抢主播放的解码带宽、也不会碰渲染线程的 D3D11 设备。三条实现约束：

1. **HDR 在取帧时色调映射**（PQ/HLG → 线性 → BT.2020→BT.709 → Reinhard → sRGB）。
   预览气泡是 UI 层内容（QML `Image`），由 Qt 合成到 HDR 交换链；不做映射会发灰发白。
2. **懒打开 + 空闲释放**：4K HEVC 的参考帧缓冲可达数百 MB，所以只在真的悬停时建解码器，
   空闲 20s 释放；另有 350ms 取帧时间预算，超预算先给手上那一帧。
3. **只保留最新请求**：快速划过进度条时合并请求，不排队。

## 10. 构建与依赖

| 依赖 | 用途 | 许可 | 形态 |
|---|---|---|---|
| FFmpeg | 解封装 / 解码 / 重采样 | LGPL-2.1+（禁 GPL 组件） | 动态库 |
| libplacebo | 画面算法 | LGPL-2.1+ | 动态库/静态 |
| Vulkan Loader | 渲染/呈现 | Apache-2.0 | 动态库 |
| Qt 6.8 | UI / 输入 / 窗口 | LGPL-3 | 动态库 |
| libass | 字幕（可选） | ISC | 动态库 |
| SDL3 | 输入（已有） | Zlib | 动态库 |

CMake 选项：

```cmake
option(CPAP_PIPELINE_FFMPEG "FFmpeg + libplacebo/Vulkan 管线" ON)
option(CPAP_RENDERER_VULKAN "唯一渲染后端（锁定）"        ON)
```

打包只带运行库（`bin/` 现有 `cpap_dist` 机制扩展），不提供依赖源码。

### 6.4.1 硬件解码帧直通（4K 关键）

4K HDR 实测（`samples/hdr-hevc.mkv`，3840x2160 HEVC Main10 + FLAC 24bit）：
- 解码在 d3d11va 上，但每帧仍会 `av_hwframe_transfer_data` 拷回 CPU 再上传 →
  4K P010 每帧 12MB，实测 CPU 94%（1080p 仅 9.9%，随像素线性增长）。
- 已实现完整链路（默认关闭）：`DecoderConfig{passthroughHwFrames, hwDevice}` 让 FFmpeg
  用渲染器的同一个 ID3D11Device 解码；`D3D11FramePlanes` 把解码纹理按 NV12/P010
  拆成两个 pl_tex 视图（R8/R8G8 或 R16/R16G16），渲染器走 `ExternalPlanes` 直接采样。
- 现状：该驱动上 `pl_render_image` 失败（libplacebo 的 d3d11 视频视图采样支持有限），
  因此 `CPAP_HW_FRAME_PASSTHROUGH=1` 仅作试验。默认仍走「硬件解码 → CPU → GPU 上传」，
  4K 可实时播放。
### 6.4 GPU 内直通（零拷贝）的实测结论

目标：视频像素全程留在显存，不做 GPU→CPU→GPU。

| 方案 | 实测结果 |
|---|---|
| Vulkan 建图 → 导 NT 句柄 → D3D11 `OpenSharedResource1` | ❌ 核显(Intel UHD)与独显(RTX 3070)均返回 `E_INVALIDARG` |
| D3D11 建共享纹理 → 导入 Vulkan | ⚠️ 仅 `SHARED_NTHANDLE \| SHARED_KEYEDMUTEX` 能创建；keyed mutex 要求每次访问 `Acquire`，Qt 的 RHI 不会做 |
| **libplacebo 的 D3D11 后端 + 与 Qt 共用同一 D3D11 设备** | ✅ 已实现（`src/pipeline/platform/win32/d3d11_context.cpp`、`gpu_video_texture.cpp`、`backend/native/d3d11_video_item.cpp`），libplacebo 已按 `-Dd3d11=enabled` 构建 |

**已打通的环节（实测）**
1. 必须使用 **Qt 实际使用的 D3D11 设备**：`QQuickGraphicsDevice::fromDeviceAndContext()`
   在 `objectCreated` 里设置会被忽略（实测 QRhi 设备指针不同），改为运行时从
   `rhi->nativeHandles()` 取 `ID3D11Device` 再 `pl_d3d11_create({device})`。
2. 不能让 libplacebo 渲染进「我们自己建的纹理」再交给 Qt：`QRhiTexture::createFrom()`
   虽能成功，但 Qt 渲染时崩溃。
3. 正确方向是 **Qt 自己创建 QRhiTexture**（带 `QRhiTexture::RenderTarget` 标志，
   否则 `pl_render_image` 失败），把 `nativeTexture().object` 交给 libplacebo 直接渲染。
4. 渲染必须在 **Qt 的渲染线程**内执行（场景图绘制时调用），否则与 RHI 争用
   D3D11 立即上下文会卡死。


→ 绘制内渲染）尚未跑通，因此 `CPAP_GPU_ZEROCOPY=1` 仅用于验证，默认仍走
「渲染 → 回读 → QSGTexture」（实测 1-2ms/帧，颜色/HDR 均正确）；
零拷贝路径已完整实现但需 `CPAP_GPU_ZEROCOPY=1` 显式开启——工作线程渲染与 GUI 线程渲染
共用同一 D3D11 设备时会出现卡死，需要在 GUI 线程渲染（`QTimer` 节拍）或改用 deferred context 才能默认启用。
## 11. 阶段计划与验收

| 阶段 | 内容 | 验收（必须同时满足 C1/C3） |
|---|---|---|
| **S0** | 契约落地（已完成：`src/pipeline/include/**`）、`VideoSurface` 按 caps 选择 | 现有功能零回归；Windows + Android 都能跑 |
| **S1** | `FFmpegDecoder` + `PlaceboVkRenderer`，Windows 静态帧（✅ 已完成） | 单帧截图与参照输出目视一致；软解/硬解都能出图 |
| **S2** | `FFmpegDecoder`+`PlaceboVkRenderer` 已接入现有 UI（`--backend native`，Windows SDR/HDR 可播）；`SceneTexture` 走「渲染→回读→QSGTexture」（1-2ms/帧），`VkImage`→`QRhiTexture` 零拷贝已验证可行待切换 | 浮层可叠在画面上 ✅；1080p60 待测 |
| **S3** | ✅ 已完成（Windows）：Qt 用 D3D11 后端 + `QSG_RHI_HDR=scrgb` 建出 scRGB 交换链；libplacebo 输出 scRGB 线性 FP16（`PL_COLOR_TRC_SCRGB`），Qt 负责 UI 的 HDR 合成 | 实测峰值 4.898（≈1000nits / 203nits 白点）证明高光未被压到 SDR；显示器 HDR 关闭时自动回落 SDR tone map |
| **S4** | Android：`AHardwareBuffer` 垫片 + AAudio | 手机/平板播放、触摸交互、旋转一致 |
| **S5** | Linux：dmabuf 垫片 + PipeWire（SDR） | Wayland/X11 播放 |
| **S6** | ✅ 已提前完成：libmpv 后端与其依赖已彻底移除，`NativePipeline` 成为唯一后端（`--backend` 参数保留但只接受 native） | UI 与既有交互零回归（`cpap_scope_tests` 基线） |

## 12. 风险与验证

| 风险 | 对策 |
|---|---|
| Qt 的 Vulkan RHI 不接受外部 `VkDevice` | **已实测通过**：需同时 `QVulkanInstance::setVkInstance()` + `QQuickGraphicsDevice::fromDeviceObjects()`，且实例必须开 surface 扩展；反向方案 `pl_vulkan_import()` 不再需要 |
| Vulkan RHI 上 `QSG_RHI_HDR` 不可用 | 路线 B 自建交换链；或 HDR 时降级并在 UI 提示 |
| `VK_KHR_external_memory_win32` 在老驱动缺失 | 回落 CPU 上传（性能差但可用），日志标注 |
| 安卓 Surface 与 Vulkan 互通差异 | 先支持 `AHardwareBuffer`（API 26+），旧机回落软解 + SurfaceView |
| 平台代码泄漏到业务层 | `check-no-platform.ps1` 增加 `pipeline/` 规则；CI 门禁 |
| UI 因能力不同而分叉 | `doc/09-ui-spec.md` 增补"能力差异只允许影响浮层载体"；offscreen 基线比对 |

验证基线：
1. `QSG_RHI_BACKEND=vulkan` + `QSG_RHI_HDR=hdr10` 日志确认交换链类型；
2. 同一帧在 SDR/HDR 两条输出路径下的截图 PSNR/ΔE 对比（允许小于阈值）；
3. `null` 后端 + offscreen 截图基线（`cpap_scope_tests` 基建扩展）；
4. 播放 4K60 HDR10 / 1080p24 SDR / 多声道直通三组素材的回归脚本。

## 13. 决策记录（追加到 `doc/12-adr.md`）

- **ADR-011**：锁定 Vulkan 作为唯一渲染 API，算法面只用 libplacebo；否决 GL/D3D11 多后端（否决理由：算法要写多份，违背 C2）。
- **ADR-012**：不再使用 `vo=wid` 原生子窗口作为主路径；保留为兼容后端的降级形态（理由：C8 叠加要求）。
- **ADR-013**：解码统一走 FFmpeg hwaccel 抽象，**只使用平台 hwaccel**（Windows d3d11va / Android mediacodec / Linux vaapi），Vulkan 不参与解码、只做画面算法；退路是软件解码。（否决理由记录：FFmpeg 的 Vulkan 解码实测崩溃；DirectShow/LAV 属平台专有且破坏 C2/C4。）
- **ADR-014**：引入闭源引擎（如 MDK）仅作为可选后端，不进默认构建（理由：自有代码开源、不盈利、只带运行库；但避免被单一供应商绑定）。**已实测（见 [18 · MDK 后端](18-mdk-backend.md)）**：MDK 的 Vulkan 渲染路径当前不可用，只能走 D3D11 foreign context，因此它无法替代本项目的 Vulkan 算法面，仅保留为 Windows 侧 HDR 增强的可选项。
- **ADR-015**：UI 一致性用"能力只影响浮层载体"规则 + offscreen 像素基线强制（理由：C3）。








