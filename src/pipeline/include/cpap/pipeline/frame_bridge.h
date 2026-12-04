// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 管线契约 · 硬件帧 → Vulkan 垫片
//
// 这是整个工程里**唯一允许出现平台图形 API** 的地方（每个平台一个实现，
// 各约 60~80 行，只做「外部内存包成 VkImage 并填 pl_frame」，不含任何算法）。
//
// | 平台    | 来源                        | Vulkan 扩展 |
// |---------|-----------------------------|-------------|
// | Windows | ID3D11Texture2D (d3d11va)   | VK_KHR_external_memory_win32 |
// | Android | AHardwareBuffer (mediacodec)| VK_ANDROID_external_memory_android_hardware_buffer |
// | Linux   | dmabuf fd + DRM modifier    | VK_EXT_external_memory_dma_buf |
// | 通用    | CPU 像素                    | —（普通纹理上传） |
#pragma once

#include <string>

#include "cpap/pipeline/video_caps.h"
#include "cpap/pipeline/video_frame.h"

namespace cpap::pipeline {

/// 平台垫片接口。实现位于 src/pipeline/platform/<platform>/。
class IFrameBridge {
public:
    virtual ~IFrameBridge() = default;

    /// 该平台是否需要垫片（FFmpeg 直接产出 VkImage 时不需要）。
    virtual bool required(FrameMemory memory) const = 0;

    /// 把硬件帧包成可被 libplacebo 使用的纹理。
    /// 返回不透明的「已导入帧」句柄，由渲染器消费后调用 release()。
    /// 句柄内部保存 VkImage + VkImageView + pl_tex，避免渲染器接触平台类型。
    virtual void* importFrame(const DecodedFrame& frame, std::string* err) = 0;

    /// 释放 importFrame 产生的资源（不影响 DecodedFrame 自身的 keepAlive）。
    virtual void releaseFrame(void* imported) = 0;

    /// 平台标识，仅用于日志/能力摘要。
    virtual const char* platformTag() const = 0;
};

} // namespace cpap::pipeline
