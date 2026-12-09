// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 管线契约 · 渲染设置（算法参数的唯一表达）
//
// 这些字段与 UI（设置 → 输出 / 视频）一一对应，但**不经过引擎的属性字符串**。
// 换引擎时行为不变：所有平台、所有解码器都喂给同一份 libplacebo 配置。
#pragma once

#include <string>
#include <vector>

#include "cpap/pipeline/video_caps.h"
#include "cpap/pipeline/video_frame.h"

namespace cpap::pipeline {

/// 缩放核（对应现有 video/scale、dscale、cscale）。
struct ScaleParams {
    std::string upscaler = "ewa_lanczossharp";
    std::string downscaler = "hermite";
    std::string chroma = "bilinear";
    double antiring = 0.6;
    bool sigmoidUpscaling = true;
    bool correctDownscaling = true;
    bool linearDownscaling = true;
};

/// 去色带（对应 video/deband*）。
struct DebandParams {
    bool enabled = true;
    int iterations = 2;
    double threshold = 32.0;
    double grain = 0.0;
};

/// 抖动与锐化。
struct DetailParams {
    std::string dither = "fruit";   ///< fruit | ordered | none
    double sharpen = 0.2;
    std::string glslShaders;        ///< 用户自定义 hook（libplacebo 用户着色器）
};

/// 色彩调整（对应 gamma/contrast/brightness/saturation/hue）。
struct ColorAdjust {
    double gamma = 0.0;
    double contrast = 0.0;
    double brightness = 0.0;
    double saturation = 0.0;
    double hue = 0.0;
};

/// 输出规格：由 IVideoSink 探测交换链后填写。
struct OutputSpec {
    int width = 0;                    ///< 交换链像素宽
    int height = 0;
    double refreshHz = 0.0;
    OutputColorSpace colorSpace = OutputColorSpace::SdrRec709;
    int bitDepth = 8;                 ///< 8 / 10 / 16
    bool hdrSupported = false;        ///< 显示器当前是否处于 HDR 模式
    double sdrWhiteNits = 203.0;      ///< SDR 白点映射到 HDR 的参考亮度
    double peakNits = 0.0;            ///< 显示器峰值亮度（0 = 未知，按 1000 处理）
};

/// 完整渲染设置（UI 唯一的算法入口）。
struct RenderSettings {
    ScaleParams scale;
    DebandParams deband;
    DetailParams detail;
    ColorAdjust adjust;

    std::string toneMapping = "bt.2390";  ///< bt.2390 | spline | mobius | clip | ...
    std::string targetTrc = "auto";       ///< auto | srgb | gamma22 | pq | hlg
    bool interpolation = false;           ///< 帧混合（由算法面实现，不依赖引擎）
    bool deinterlace = true;

    /// HDR 直通：源 HDR 且输出支持时，不与 SDR 做 tone map
    bool preferHdrPassthrough = true;

    /// 用户覆盖的 Vulkan 设备/队列（空 = 自动）
    int vulkanDeviceIndex = -1;
};

} // namespace cpap::pipeline
