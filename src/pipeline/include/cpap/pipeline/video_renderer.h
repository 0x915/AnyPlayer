// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 管线契约 · 视频渲染器（唯一实现：libplacebo on Vulkan）
//
// 设计要点：
//   · 算法：全部在 libplacebo（缩放/色度/去色带/抖动/色调映射/HDR 元数据）
//   · 设备：Vulkan（与 Qt 共享同一个 VkDevice，见 video_sink.h）
//   · 平台：不出现任何平台 API；硬件帧通过 IFrameBridge 变成纹理
//
// 这样「一份算法跨三平台」，而每个平台只剩 3 个几十行的导入垫片。
#pragma once

#include <functional>
#include <string>

#include "cpap/pipeline/render_settings.h"
#include "cpap/pipeline/video_caps.h"
#include "cpap/pipeline/video_frame.h"

namespace cpap::pipeline {

/// 渲染目标：由 IVideoSink 提供。可同时被 Qt 场景图采样（纹理路线），
/// 或直接作为自建交换链的 backbuffer（呈现路线）。
struct RenderTarget {
    int width = 0;
    int height = 0;
    int bitDepth = 8;                 ///< 8 / 10(FP16 时为 16)
    OutputColorSpace colorSpace = OutputColorSpace::SdrRec709;
    bool hdrMetadata = false;
    /// 显示器峰值亮度（nits）。HDR 目标必须给出，否则 libplacebo 会把目标当成
    /// SDR（≈80nits）从而把所有高光压平，画面发灰发暗。
    double peakNits = 0.0;
    /// 不透明的后端资源（VkImage / VkSwapchain 由 sink 解释）
    void* native = nullptr;
};

/// 需要叠加在画面之上的图层（字幕、OSD、缩略图 UI）。
/// 统一交给算法面合成，避免「平台各自画 UI」。
struct OverlayLayer {
    enum class Kind { Text, Bitmap } kind = Kind::Bitmap;

    /// 目标位置与显示尺寸（渲染目标的像素）。d 为 0 时回退到 pixelWidth/Height。
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    /// 位图实际像素尺寸。可以与 width/height 不同：字幕超采样时位图更大，
    /// 由 GPU 在合成时采样缩小（视频不需要跟着放大）。
    int pixelWidth = 0;
    int pixelHeight = 0;

    const uint8_t* pixels = nullptr;  ///< RGBA8，kind == Bitmap
    int stride = 0;

    /// 位图内容版本号。相同表示内容没变，渲染器可以复用上次上传的纹理。
    uint64_t revision = 0;

    int sourceWidth() const { return pixelWidth > 0 ? pixelWidth : width; }
    int sourceHeight() const { return pixelHeight > 0 ? pixelHeight : height; }
};

class IVideoRenderer {
public:
    virtual ~IVideoRenderer() = default;

    /// 初始化（Vulkan 设备由 sink 提供并保证与 Qt 共享）。
    virtual bool init(const RenderSettings& settings, const OutputSpec& out,
                      void* vkContext, std::string* err) = 0;

    /// 运行期修改设置（设置面板「应用」时调用，不重建设备）。
    virtual void updateSettings(const RenderSettings& settings) = 0;

    /// 输出规格变化（窗口缩放、HDR 开关、刷新率变化）。
    virtual void updateOutput(const OutputSpec& out) = 0;

    /// 渲染一帧 + 叠加层，写入 target。
    /// imported 来自 IFrameBridge::importFrame（可为空：此时用 CPU 帧路径）。
    virtual bool render(const DecodedFrame& frame, void* imported,
                        const std::vector<OverlayLayer>& overlays,
                        const RenderTarget& target, std::string* err) = 0;

    /// 空帧（无媒体）时清屏。
    virtual void clear(const RenderTarget& target) = 0;

    /// 当前实际输出色彩空间（用于「媒体信息」展示与 HDR 回落提示）。
    virtual OutputColorSpace outputColorSpace() const = 0;
};

} // namespace cpap::pipeline
