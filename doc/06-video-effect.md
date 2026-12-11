# 06 · 视频效果面

> 效果面允许完全分叉。**Windows 主路径为原生窗口 + D3D11 + HDR 直通**；
> 其他平台保留 Qt FBO（SDR）作为回退。

## 1. 组件选择

| 能力 | 方案 |
|---|---|
| 解封装 / 解码 / 字幕 / 同步 | **libmpv**（≥ 0.38，`gpu-next`） |
| 硬解 | mpv 自动：`d3d11va` / `vaapi` / `mediacodec` |
| 渲染 | `vo=gpu-next`（libplacebo） |
| HDR | `--target-colorspace-hint=yes` + 10bit 交换链 |
| 滤镜 | libplacebo：缩放、锐化、去色带、色调映射、抖动 |
| 音频 | mpv `ao`（见 07） |

## 2. 呈现抽象

```cpp
// src/player/include/cpap/player/video_presenter.h
class IVideoPresenter {
public:
    virtual bool available() const = 0;
    virtual bool nativeWindow() const { return false; }  // true = 原生窗口（HDR）
    virtual QQuickItem* createItem(QQuickItem* parent) = 0;
    virtual void attach(IPlayerBackend* backend) = 0;
    virtual HdrKind outputHdrKind() const = 0;
};
```

| 实现 | 平台 | 路径 | HDR | UI 叠加 |
|---|---|---|---|---|
| `MpvNativeVideoPresenter` | **Windows（主）** | 子 HWND + `--wid`，mpv 自建 D3D11 交换链 | ✅ 直通 | 菜单/弹窗为独立窗口，可覆盖 |
| `MpvVideoPresenter` | 非 Windows / 回退 | libmpv render API → Qt FBO | ❌ SDR | ✅ |
| `NullVideoPresenter` | 无 mpv | 占位 | — | — |

## 3. Windows 原生窗口（主路径）

### 3.1 子窗口

`MpvNativeVideoItem` 在 Qt 窗口内创建一个子 HWND：

```
CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
                L"STATIC", L"",
                WS_CHILD | WS_VISIBLE | SS_BLACKRECT, ...)
```

| 标志 | 作用 |
|---|---|
| `WS_EX_TRANSPARENT` | **鼠标事件穿透给 Qt 主窗口**（左键/右键/滚轮仍由 InputRouter 处理） |
| `WS_EX_NOACTIVATE` | 子窗口不抢焦点 |
| `SS_BLACKRECT` | 无媒体时黑底 |

几何同步：`mapToScene(0,0)` × devicePixelRatio → `SetWindowPos`。
视频区域尺寸变化（窗口缩放、侧栏开关、全屏）都会触发。

### 3.2 mpv 初始化

```cpp
wid=<子窗口 HWND>
vo=gpu-next
gpu-api=d3d11
gpu-context=d3d11
target-colorspace-hint=yes    // HDR 直通
hdr-compute-peak=yes
tone-mapping=bt.2390          // SDR 显示时的回退
```

初始化是**延迟**的：`MpvPlayer` 创建 handle 后先不 `mpv_initialize`，
等子窗口 HWND 就绪再设置 `wid` 并初始化，然后加载挂起的文件。

### 3.3 HDR 判定

不依赖“显示器是否 HDR”的猜测，而是读取 mpv 的**实际输出色彩空间**：

```cpp
gamma     = mpv_get_property("video-out-params/gamma")      // pq / hlg / srgb
primaries = mpv_get_property("video-out-params/primaries")  // bt.2020 / bt.709
```

| 条件 | `HdrKind` |
|---|---|
| `gamma ∈ {pq, st2084}` 且 `primaries = bt.2020` | `Hdr10` |
| `gamma = hlg` | `Hdr10` |
| 其他 | `Sdr` |

**实测**（HDR10 样本 + 本机显示器）：

```
VO: [gpu-next] 1280x720 d3d11[p010]
vo colorspace: pq|bt.2020
srcHdr hdr10  outHdr hdr10
```

`p010` = 10bit 交换链；`pq|bt.2020` = HDR10 输出。

### 3.4 与 UI 的关系

- 视频子窗口覆盖视频区域，**底部工具栏/右侧面板在区域之外**，不受影响；
- 右键菜单、选项窗口是独立顶层窗口，`popupType: Popup.Window` 保证在视频之上；
- 全屏且控制条显示时，视频区域让出底部空间（避免子窗口遮挡控制条）；
  控制条自动隐藏后视频扩展为全屏。

## 4. 回退路径（FBO）

非 Windows 或原生窗口创建失败时使用：

```cpp
vo=libmpv; gpu-api=opengl
mpv_render_context_create(...)
mpv_render_context_render({OPENGL_FBO, FLIP_Y})
```

- 输出 RGBA8 sRGB → **SDR**，HDR 源由 libplacebo tone map；
- 初始化顺序：`initializeRenderApi()`（不 flush）→ 渲染器创建上下文 →
  `setRenderContextReady(true)` → 加载文件。

### 4.1 Vulkan 后端（跨平台目标）

效果面统一走 mpv `gpu-next` + libplacebo；Vulkan 与 D3D11/GLES 共用同一套 shader
（锐化、deband、上/下采样、tone mapping），切换后端不改变滤镜参数。

| 平台 | 上下文 | 状态 |
|---|---|---|
| Windows | `gpu-api=vulkan` + `gpu-context=winvk` + `--wid`(HWND) | ✅ 已验证 HDR10 直通 |
| Linux X11 | `x11vk` + `--wid`(Window) | 待验证 |
| Linux Wayland | `waylandvk` | 待验证 |
| Android | `androidvk` + `--wid`(Surface) | 预编译 libmpv 未包含，需自行构建 |

Windows 验证记录（`samples/hdr10.mp4`）：

```
GPU backend: vulkan (winvk)
vo=gpu-next
hwdec=nvdec
vo colorspace: pq|bt.2020
outHdr hdr10
```

命令行：`cpap_app.exe --vk` 或 `--gpu vulkan` / `--gpu d3d11`（默认 D3D11）。

持久化：选项 → 播放 → 输出 → **渲染 API**（`video/gpuApi` = auto/vulkan/d3d11），
启动时在创建 mpv 之前读取并写入 `CPAP_MPV_GPU`；修改后**重启生效**，
命令行参数仍可覆盖。

> HDR 直通不需要 HDR 显示器：在不支持 HDR 的显示设备上，PQ/BT.2020 未做
> tone mapping 时会呈现**发灰/发白**，这本身就是直通生效的视觉信号；
> 自动化验收仍以 `video-out-params = pq|bt.2020` 与 `outHdr = hdr10` 为准。

## 5. 缩放与画面

| 项 | 规则 |
|---|---|
| 默认 | `keepaspect=yes`，按比例适应窗口（letterbox） |
| 上采样 | `scale`（默认 `ewa_lanczossharp`） |
| 下采样 | `dscale`（默认 `hermite`） |
| 色度 | `cscale`（默认 `bilinear`） |
| 抗振铃 | `scale-antiring` / `cscale-antiring`（0–1） |
| 锐化 | `sharpen`（0–1.5，libplacebo unsharp） |
| 去色带 | `deband` + `deband-iterations` + `deband-threshold` / `deband-grain` |
| 线性光下采样 | `correct-downscaling` / `linear-downscaling` |
| S 曲线上采样 | `sigmoid-upscaling` |
| 插帧 | `interpolation` + `tscale=oversample` |
| 去隔行 | `deinterlace=auto` |
| 色彩 | `gamma` / `contrast` / `brightness` / `saturation` / `hue`（-100–100） |
| 伽马曲线 | `target-trc=auto|bt.1886|srgb|gamma2.2` |
| 色调映射 | `tone-mapping=bt.2390|spline|mobius|clip` |
| 抖动 | `dither=fruit|ordered|no` |

### 5.1 与 madVR 的对应关系

| madVR | mpv / libplacebo | 说明 |
|---|---|---|
| NGU / NGU Sharp | `scale=ewa_lanczossharp` | 高质量上采样 |
| SSIM / Jinc | `dscale=hermite/lanczos` | 下采样 |
| RCA（去压缩伪影） | `deband` + `sharpen` 组合 | 近似，非同等算法 |
| Sharpen edges / thin edges | `sharpen` | 边缘增强 |
| Enhance detail | `sharpen` + `scale-antiring` | 近似 |
| Deband | `deband` | 直接对应 |
| Dither | `dither=fruit` | 直接对应 |
| Smooth Motion | `interpolation` + `video-sync=display-resample` | 帧插值 |
| HDR tone mapping | `tone-mapping=bt.2390` 等 | 直接对应 |

> mpv 没有 madVR 的神经网络类算法；上表是能力等价，不是逐算法复刻。

### 5.2 运行时应用

`IPlayerBackend::setVideoOption(name, value)`：

- 初始化前 → `mpv_set_option_string`（作为启动选项）；
- 初始化后 → `mpv_set_property_string`，失败回退 `set` 命令。

设置窗口“画面”页与右键菜单“画面”子菜单都走这一条路径。

## 6. 关键 mpv 属性

| 属性 | 用途 |
|---|---|
| `time-pos` / `duration` | 进度 |
| `pause` | 播放/暂停 |
| `width` / `height` / `container-fps` | 视频信息 |
| `video-params/gamma|primaries` | 源色彩空间 |
| `video-out-params/gamma|primaries` | **实际输出色彩空间（HDR 判定）** |
| `hwdec-current` | 当前硬解 |
| `eof-reached` / `idle-active` | 结束/空闲 |
| `track-list/*` / `aid` / `sid` | 轨道 |
| `speed` / `volume` / `mute` | 传输控制 |

## 7. 已知限制

| 风险 | 说明 |
|---|---|
| HDR 需要显示器开启 HDR | 否则 mpv 自动 tone map 到 SDR |
| Dolby Vision | 只能由平台解码器直通，不处理 |
| HDR10+ | 动态元数据透传，不做解析 |
| 非 Windows 无 HDR | FBO 路径固定 SDR |
| 子窗口不在 Qt 场景内 | 截图工具需抓屏，`PrintWindow` 可能缺失视频层 |

## 8. NativePipeline（FFmpeg + libplacebo + Qt scRGB）HDR 直通检查表

自研管线把画面渲染进 Qt 的 FP16 场景纹理，再由 Qt 合成到 scRGB 交换链。
下面三条缺一条就会「发灰、发暗、饱和度低」，实测（`samples/hdr-hevc.mkv`，
930nits 显示器，SDR 白点 160nits）：

| 要点 | 做法 | 漏掉的后果 |
|---|---|---|
| 源的色彩信息必须到渲染器 | `FfmpegDecoder::decodeToOutput()` 里硬解帧也要填 `DecodedFrame::color`，帧上没有 VUI 时用 `codecpar`（`streamColor_`）兜底，再没标注才按 BT.709 猜 | 源被当 SDR：PQ 数据当 gamma 处理，输出峰值卡在 1.0（≈80nits），画面灰暗 |
| 目标要有峰值亮度 | `RenderTarget::peakNits`（DXGI `MaxLuminance`，930）→ `fillTargetFrame()` 写 `dst.color.hdr.max_luma` | `max_luma=0` 时 libplacebo 把 scRGB 目标当 SDR，全部高光压到 1.0 |
| UI 颜色要线性化 | 见 `doc/09` §7.1（`Mpc.lin()`） | QML 的 sRGB 值被当线性光，深色亮约 9 倍，UI 发白发灰 |
| 改设置要推给渲染器 | `NativePlayer::setVideoOption()` 末尾 `renderer_->updateSettings(settings_)`（渲染器只持有 `init()` 时的副本） | 播放中调滤镜/调色/色调映射只改本地副本，画面完全不变（重开文件才生效） |
| 用户着色器别用不可缩放阶段 + `//!SAVE` | 锐化走 `pl_mpv_user_shader_parse`，`//!HOOK OUTPUT` + `//!BIND HOOKED` 就地修改 | `OUTPUT/PRE_OUTPUT/SCALED` 阶段带 `//!SAVE`/`//!WIDTH` 会被 libplacebo 静默跳过，钩子建了却毫无效果 |
| HDR 请求要跟着显示器状态走 | `WinPlatform::configureGraphics()` 只在 `displayHdrActive()` 为真时才设 `QSG_RHI_HDR=scrgb` | D3D11 后端会自行拒绝（`isFormatSupported` 查 DXGI 色彩空间），但 **Vulkan 后端只匹配 surface 格式**，Windows HDR 关闭时照样建出 scRGB 交换链，画面按线性输出却被 SDR 合成器解释 |

### 8.1 后端选择：D3D11 还是 Vulkan

启动时**不指定就由平台决定**（Windows → D3D11，因为它能共享 D3D11 设备做零拷贝），
也可以用启动参数强制指定：

```powershell
cpap_app.exe --rhi=vulkan "影片.mkv"   # 强制 Vulkan（视频回落 CPU 回读）
cpap_app.exe --rhi=d3d11  "影片.mkv"   # 强制 D3D11
cpap_app.exe --rhi=auto   "影片.mkv"   # 交回平台默认（同不指定）
```

取值：`auto` / `d3d11` / `d3d12` / `vulkan` / `opengl` / `metal` / `null`（别名 `vk`、`gl`、`d3d`）；
未知取值会打一条警告并继续用平台默认。命令行优先于环境变量 `QSG_RHI_BACKEND`。

Qt 6.8.3 的 Vulkan 后端**支持 scRGB HDR 交换链**（匹配
`VK_FORMAT_R16G16B16A16_SFLOAT` + `VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT`），
实测 `--rhi=vulkan` 能正常建出 scRGB 并输出 HDR：

| 项 | D3D11（默认） | Vulkan |
|---|---|---|
| Qt UI + HDR 交换链 | ✅ | ✅ |
| 视频零拷贝 | ✅ 共享 Qt 的 D3D11 设备 | ❌ 回落 CPU 回读（4K FP16 每帧 ~33MB） |
| HDR 元数据来源 | DXGI（真实 SDR 白点/峰值） | Qt 给的是默认值（200 / 1000nits），需用平台 DXGI 值覆盖 |
| 硬件解码直通 | ✅ D3D11VA 纹理直接 wrap | ❌ 需跨 API 互操作，或改软解 |
| HDR 关闭时的回退 | ✅ Qt 自动拒绝 scRGB | ⚠️ 需自己按 `displayHdrActive()` 把关（已修） |

要拿到 Vulkan 下的零拷贝，路线是：用 `QRhiVulkanNativeHandles` 拿 Qt 的 VkDevice →
`pl_vulkan_import()` 让 libplacebo 复用同一设备 → 把 Qt 纹理的 VkImage 用
`pl_vulkan_wrap()` 包成渲染目标，并在每帧用 `pl_vulkan_hold/release` 处理布局与队列
归属（Qt 采样需要 `SHADER_READ_ONLY_OPTIMAL`）。硬件帧还需 D3D11↔Vulkan 互操作，
否则要关掉 hwdec 直通。

`DetailParams::sharpen` 用 mpv 用户着色器实现（4 邻域反锐化掩模，强度即参数）；
`DetailParams::glslShaders`（用户自定义 hook）尚未接入。

验证手段：`cpap_app.exe <媒体> --grab out.png --grab-exit` 会打印回读格式、SDR 白点、
显示器峰值与采样点线性值，并另存 `out.pfm`（线性 scRGB 浮点）。拿
`ffmpeg -i in.mkv -frames:v 1 -vf "zscale=t=linear:npl=80,format=gbrpf32le" ref.raw`
的峰值/均值对照即可判断 HDR 是否真的直通（正确时峰值远大于 1.0）。
