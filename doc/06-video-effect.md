# 06 · 视频效果面

> 效果面允许完全分叉。本文定义**契约**与**分阶段实现**，不要求三平台一致。

## 1. 组件选择

| 能力 | 方案 |
|---|---|
| 解封装 / 解码 / 字幕 / 同步 | **libmpv**（≥ 0.38，`gpu-next`） |
| 硬解 | mpv 自动：`d3d11va` / `vaapi` / `mediacodec` |
| 渲染 | mpv `gpu-next`（libplacebo） |
| tone mapping | libplacebo（BT.2390 / spline） |
| 色度转换 | GPU shader（mpv 内部） |

**不自研解码器，不自研色彩管线。** 理由见 [ADR-006](12-adr.md)。

## 2. 抽象

```cpp
// src/player/include/cpap/player/video_presenter.h   （Qt 层，允许 Qt 类型）
class IVideoPresenter {
public:
    virtual ~IVideoPresenter() = default;

    /// 返回可嵌入 QML 的渲染项（FBO 路径）或占位项（原生窗口路径）
    virtual QQuickItem* createItem(QQuickItem* parent) = 0;

    /// 绑定播放后端。必须先于首帧。
    virtual void attach(IPlayerBackend* backend) = 0;

    /// 当前是否直通 HDR（只读，用于设置页展示）
    virtual HdrKind outputHdrKind() const = 0;
};
```

| 实现 | 平台 | 视频路径 | HDR | UI 叠加 |
|---|---|---|---|---|
| `MpvFboPresenter` | 全平台 | mpv render API → Qt FBO | ❌（tone map 到 SDR） | ✅ |
| `MpvNativeWindowPresenter` | Windows（`wid`）/ Android（SurfaceView） | mpv 自建交换链 | ✅ | Windows ❌ / Android ✅ |

**v0.1 只实现 `MpvFboPresenter`。** `MpvNativeWindowPresenter` 在 v1.0 按平台启用，接口已预留。

## 3. v0.1：FBO 渲染路径

### 3.1 初始化

```cpp
// 强制 Qt 使用 OpenGL RHI（mpv render API 只支持 GL）
QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);

// 创建 mpv
mpv_create();
mpv_set_option_string(mpv, "vo",              "libmpv");
mpv_set_option_string(mpv, "hwdec",           "auto-safe");
mpv_set_option_string(mpv, "gpu-api",         "opengl");
mpv_set_option_string(mpv, "vd-lavc-dr",      "yes");
mpv_set_option_string(mpv, "tone-mapping",    "auto");
mpv_set_option_string(mpv, "hdr-compute-peak","yes");
mpv_initialize(mpv);
```

### 3.2 渲染（场景图线程）

```cpp
void MpvRenderer::initialize() {          // GL 上下文已 current
    mpv_opengl_init_params gl{ get_proc_address, nullptr };
    mpv_render_param params[] = {
        { MPV_RENDER_PARAM_API_TYPE,           (void*)MPV_RENDER_API_TYPE_OPENGL },
        { MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl },
        { MPV_RENDER_PARAM_INVALID,            nullptr },
    };
    mpv_render_context_create(&ctx_, player_->handle(), params);

    mpv_render_context_set_update_callback(ctx_, [](void* p) {
        // mpv 线程 → 场景图线程
        QMetaObject::invokeMethod(static_cast<MpvRenderer*>(p),
                                  &MpvRenderer::onMpvUpdate, Qt::QueuedConnection);
    }, this);
}

void MpvRenderer::render() {
    if (!dirty_) return;
    dirty_ = false;
    mpv_opengl_fbo fbo{ (int)framebufferObject(), width_, height_, 0 };
    int flip = 1;
    mpv_render_param params[] = {
        { MPV_RENDER_PARAM_OPENGL_FBO, &fbo  },
        { MPV_RENDER_PARAM_FLIP_Y,     &flip },
        { MPV_RENDER_PARAM_INVALID,    nullptr },
    };
    mpv_render_context_render(ctx_, params);
}
```

**三条硬性约束：**

| 约束 | 原因 |
|---|---|
| `mpv_render_context_render` 只在场景图线程调用 | 上下文绑定 |
| `update()` 不能从 mpv 回调直接调用 | 需 `QueuedConnection` 投递 |
| 调整大小时用 `mpv_render_context_render` 前更新 FBO 尺寸 | 否则拉伸 |

### 3.3 色彩（v0.1 的真相）

FBO 是 **RGBA8 sRGB**，所以 v0.1 全平台输出 SDR：

- HDR 源 → libplacebo tone map → SDR（正确，但不直通）；
- 广色域源 → 映射到 sRGB；
- 10bit 源 → 8bit（会有轻微 banding）。

**这是 v0.1 的明确妥协**，不是缺陷；HDR 在 v1.0 通过 `MpvNativeWindowPresenter` 提供。

## 4. v1.0：HDR 直通

### 4.1 直通的硬条件

| 环节 | 要求 |
|---|---|
| 位深 | ≥ 10 bit |
| 传输函数 | PQ / HLG |
| 色域 | BT.2020 |
| 元数据 | HDR10 静态 / HDR10+ / DV（仅直通） |
| 中间缓冲 | 不得经过 8-bit sRGB |

### 4.2 各平台做法

| | Windows | Android | Linux |
|---|---|---|---|
| 载体 | 子 HWND（`--wid`） | `SurfaceView` + `ANativeWindow` | Wayland subsurface |
| 交换链 | mpv 自建 D3D11 | mpv 自建 GLES | mpv 自建 GL/Vulkan |
| 元数据 | `--target-colorspace-hint=yes` | `ANativeWindow_setBuffersDataSpace` | Wayland color-management |
| UI 叠加 | **不支持**（子窗口在上） | 支持（SurfaceView 在下） | 支持（subsurface 在下） |
| 成熟度 | 好 | 好 | 差（KMS/合成器支持有限） |

### 4.3 与 UI 的关系

`MpvNativeWindowPresenter` 在桌面上要求 **UI 不覆盖视频区域**：

- 控制条放在视频下方（letterbox 区域），或
- 控制条自动隐藏且不接收鼠标（不可接受），或
- 升级为“单交换链自合成”（见 [ADR-007](12-adr.md) 的备选方案，v2 讨论）。

**v1.0 的桌面策略：控制条位于视频区域之外。** 移动端不受影响。

### 4.4 字幕

字幕由 mpv 在视频交换链内渲染（`--sub-auto=fuzzy`，libass）。
- SDR：mpv 默认样式；
- HDR：mpv 按参考白点 203 nits 渲染，与视频亮度一致；
- **禁止**在 Qt 层再画一层字幕（会变成 SDR 白，覆盖 HDR 画面）。

## 5. 源能力与回退

```
探测文件 → 是否 HDR 源？
   ├─ 否 → 普通 SDR 路径（v0.1/v1.0 相同）
   └─ 是 → 显示器是否 HDR？
        ├─ 是 → 有 NativeWindowPresenter 且平台支持？
        │        ├─ 是 → 直通
        │        └─ 否 → tone map 到 SDR
        └─ 否 → tone map 到 SDR
```

回退全程由 mpv 完成，UI 只读 `HdrKind` 展示，不做决定。

## 6. 关键 mpv 属性

| 属性 | 用途 |
|---|---|
| `time-pos` / `duration` | 进度 |
| `pause` | 播放/暂停 |
| `volume` / `mute` | 音量 |
| `speed` | 倍速 |
| `video-params/*` | 分辨率、色深、色彩空间 → `MediaInfo` |
| `hwdec-current` | 当前硬解 → 设置页 |
| `vo-configured` | 首帧信号 |
| `track-list` | 音轨/字幕轨 |
| `aid` / `sid` / `sub-visibility` | 轨道选择 |
| `eof-reached` | 播放结束 |
| `idle-active` | 空闲 |
| `demuxer-cache-state` | 缓冲（网络源） |
| `drop-frame-count` / `vo-drop-frame-count` | 性能面板 |

## 7. 首帧与黑屏

| 状态 | UI |
|---|---|
| `Opening` | 显示加载指示，保留上一帧或黑底 + 标题 |
| `Buffering` | 角标“缓冲中” |
| 首帧到达（`vo-configured` + 首帧渲染） | 淡入 200ms |
| `Ended` | 显示重播按钮 |

## 8. 性能约束

| 项 | 目标 |
|---|---|
| 4K60 硬解 | 丢帧 < 0.5% |
| 1080p 软解 | 丢帧 < 1% |
| FBO 上传 | 零 CPU 拷贝（mpv 直接渲染进 FBO） |
| 渲染线程阻塞 | 单帧 < 8ms |

## 9. 已知风险

| 风险 | 缓解 |
|---|---|
| 强制 OpenGL RHI 后，Qt 在某些 Windows 驱动上回退软件渲染 | 启动时检查 `QSGRendererInterface::graphicsApi()`，异常时提示 |
| Wayland 下 OpenGL 与 mpv 上下文共享 | v1.0 用 mpv 自建上下文，规避 |
| HDR 与 UI 叠加不可兼得（桌面） | 记录为产品约束，v1.0 采用“控件在视频外” |
| 离开播放页会销毁渲染上下文（Loader 切换） | v0.1 接受短暂黑屏；v0.2 用 `StackLayout` 保活播放页 |
| 退出时 mpv vo 与 GL 上下文可能互等 | `aboutToQuit` 先 `stop()` 释放 vo，再销毁窗口（已实测 8 次无挂起） |
| 子窗口在 Windows 上不跟随 DPI 缩放 | v1.0 处理 `WM_DPICHANGED` |
