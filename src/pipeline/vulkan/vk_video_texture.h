// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 视频纹理：libplacebo 渲染到 videoImage，随后一次 GPU 内 blit 到 displayImage，
// displayImage 只交给 Qt 采样。两方各自独占一张图，避免 wrap/hold/release 的所有权歧义
//（实测：把 wrapped 图像直接交给 Qt 采样会得到黑帧）。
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

    bool create(VkContext& ctx, int width, int height, OutputColorSpace space, std::string* err);
    void destroy();

    bool valid() const { return tex_ != nullptr; }
    /// 渲染目标（libplacebo 专用）。
    pl_tex placeboTexture() const { return tex_; }
    /// 采样目标（Qt 专用）；每帧渲染后调用 copyToDisplay()。
    VkImage displayImage() const { return display_; }
    int width() const { return width_; }
    int height() const { return height_; }

    /// videoImage → displayImage 的 GPU 内拷贝（含布局切换）。
    bool copyToDisplay(std::string* err);

private:
    bool createImage(VkFormat format, VkImage* image, VkDeviceMemory* memory, std::string* err);

    VkContext* ctx_ = nullptr;
    VkFormat format_ = VK_FORMAT_UNDEFINED;
    VkImage video_ = VK_NULL_HANDLE;
    VkDeviceMemory videoMemory_ = VK_NULL_HANDLE;
    VkImage display_ = VK_NULL_HANDLE;
    VkDeviceMemory displayMemory_ = VK_NULL_HANDLE;
    pl_tex tex_ = nullptr;
    int width_ = 0;
    int height_ = 0;
};

} // namespace cpap::pipeline
