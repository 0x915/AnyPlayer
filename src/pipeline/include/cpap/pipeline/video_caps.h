// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 管线契约 · 能力声明
//
// 这一层是「后端 → UI」的唯一事实来源：引擎/解码器/渲染器/呈现各自能做什么，
// 由后端在启动时填写一次，UI 只读、不分支（详见 doc/17-pipeline-architecture.md）。
//
// 本文件不得包含 Vulkan / FFmpeg / 平台头文件；只允许 Qt Core 的基础类型，
// 保证契约层在三个平台上完全一致。
#pragma once

#include <QString>

namespace cpap::pipeline {

/// 解码来源。跨平台可用的只有 FFmpeg 的 hwaccel 抽象与软件解码；
/// mpv 作为「引擎自解码」的兼容后端存在。
enum class DecoderKind {
    None = 0,
    FFmpegSw,      ///< FFmpeg 软件解码（兜底）
    FFmpegHw,      ///< FFmpeg + AVHWDeviceContext（d3d11va / mediacodec / vaapi / vulkan）
    EngineInternal ///< 引擎自己解码（libmpv）
};

/// 画面算法实现。刻意只有一个值：所有平台共用 libplacebo on Vulkan。
/// 保留枚举是为了将来能表达「引擎自绘」而不改 UI 契约。
enum class RendererKind {
    None = 0,
    VulkanPlacebo, ///< 自研管线：libplacebo on Vulkan（唯一算法实现）
    EngineInternal ///< 引擎自绘（mpv vo=gpu-next + gpu-api=vulkan）
};

/// 呈现方式。
enum class SinkKind {
    None = 0,
    SceneTexture,  ///< 渲染结果作为 QML 场景图纹理 → UI 可自由叠加
    NativeSurface, ///< 引擎/管线自建原生表面（HWND / ANativeWindow / wl_surface）
    Software       ///< CPU 帧 → QSGTexture（测试、截图、兜底）
};

/// 输出色彩空间。HDR 直通必须同时满足「源 HDR」+「显示 HDR」+「交换链支持」。
enum class OutputColorSpace {
    Unknown = 0,
    SdrRec709,
    Hdr10Pq,        ///< BT.2020 + PQ + 静态元数据
    ScRgbLinear,    ///< FP16 扩展线性 sRGB（Windows 推荐）
    DisplayP3Linear
};

/// 后端能力声明。UI 只能据此决定「浮层用什么载体绘制」，
/// 不允许据此改变布局、尺寸、层级与交互。
struct VideoCaps {
    DecoderKind decoder = DecoderKind::None;
    RendererKind renderer = RendererKind::None;
    SinkKind sink = SinkKind::None;

    bool sceneTexture = false;   ///< 可被 QML 场景图采样 → 浮层可在场景内叠加
    bool nativeSurface = false;  ///< 只能自绘到原生表面 → 浮层需穿透窗
    bool software = false;

    bool hdrPassthrough = false; ///< 源 HDR 元数据可原样送到显示
    bool hdrToSdrToneMap = true; ///< 能把 HDR 映射到 SDR 输出
    bool scrgb = false;          ///< 支持 FP16 线性交换链
    bool hdr10 = false;          ///< 支持 HDR10(PQ) 交换链
    bool dolbyVision = false;    ///< 支持 DV（取决于解码器与算法面）

    int maxBitDepth = 8;         ///< 处理管线最大位深（10/12/16）
    int maxWidth = 0;            ///< 0 = 不限制
    int maxHeight = 0;

    bool playableOverlay = false; ///< 是否允许「视频上方直接绘制 QML 浮层」

    /// 人类可读摘要，仅用于「媒体信息」面板，例如
    /// "ffmpeg-hw(d3d11va) / vulkan+libplacebo / scene-texture / HDR10"
    QString detail;
};

} // namespace cpap::pipeline
