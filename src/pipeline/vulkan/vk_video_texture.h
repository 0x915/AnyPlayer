// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 零拷贝视频纹理：一张 VkImage 同时被 libplacebo 渲染、被 Qt 场景图采样。
//
// 所有权：VkImage 由本类创建/销毁；pl_tex 只是包装（pl_vulkan_wrap），
// 生命周期必须短于图像。这正是 doc/17 §6.3 路线 A（场景纹理）的落点。
#pragma once

#include <string>

#include <vulkan/vulkan.h>

#include <libplacebo/gpu.h>

#include "cpap/pipeline/video_caps.h"

namespace cpap::pipeline {

class VkContext;

class VkVideoTexture {
public:
    VkVideoTexture() = default;
    ~VkVideoTexture();

    VkVideoTexture(const VkVideoTexture&) = delete;
    VkVideoTexture& operator=(const VkVideoTexture&) = delete;

    /// 按输出色彩空间选择格式：SDR → RGBA8，HDR → RGBA16F。
    bool create(VkContext& ctx, int width, int height, OutputColorSpace space,
                std::string* err);
    void destroy();

    bool valid() const { return tex_ != nullptr; }
    pl_tex placeboTexture() const { return tex_; }
    VkImage image() const { return image_; }
    VkFormat format() const { return format_; }
    int width() const { return width_; }
    int height() const { return height_; }

private:
    VkContext* ctx_ = nullptr;
    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    VkFormat format_ = VK_FORMAT_UNDEFINED;
    pl_tex tex_ = nullptr;
    int width_ = 0;
    int height_ = 0;
};

} // namespace cpap::pipeline
