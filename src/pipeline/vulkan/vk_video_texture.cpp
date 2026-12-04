// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/vulkan/vk_video_texture.h"

#include <libplacebo/vulkan.h>

#include "pipeline/vulkan/vk_context.h"

namespace cpap::pipeline {

namespace {

uint32_t findMemoryType(VkPhysicalDevice phys, uint32_t bits, VkMemoryPropertyFlags want)
{
    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(phys, &props);
    for (uint32_t i = 0; i < props.memoryTypeCount; i++) {
        if ((bits & (1u << i)) && (props.memoryTypes[i].propertyFlags & want) == want)
            return i;
    }
    return 0;
}

} // namespace

VkVideoTexture::~VkVideoTexture()
{
    destroy();
}

bool VkVideoTexture::create(VkContext& ctx, int width, int height, OutputColorSpace space,
                            std::string* err)
{
    destroy();
    ctx_ = &ctx;
    width_ = width;
    height_ = height;

    const bool hdr = space == OutputColorSpace::Hdr10Pq || space == OutputColorSpace::ScRgbLinear;
    format_ = hdr ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM;

    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format_;
    info.extent = {uint32_t(width), uint32_t(height), 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT
                 | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    if (vkCreateImage(ctx.device(), &info, nullptr, &image_) != VK_SUCCESS) {
        *err = "vkCreateImage 失败";
        return false;
    }

    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(ctx.device(), image_, &req);
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = findMemoryType(ctx.physicalDevice(), req.memoryTypeBits,
                                           VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(ctx.device(), &alloc, nullptr, &memory_) != VK_SUCCESS
        || vkBindImageMemory(ctx.device(), image_, memory_, 0) != VK_SUCCESS) {
        *err = "视频纹理内存分配失败";
        destroy();
        return false;
    }

    pl_vulkan_wrap_params wrap = {};
    wrap.image = image_;
    wrap.width = width;
    wrap.height = height;
    wrap.format = format_;
    wrap.usage = info.usage;
    tex_ = pl_vulkan_wrap(ctx.gpu(), &wrap);
    if (!tex_) {
        *err = "pl_vulkan_wrap 失败（图像格式/用法不受支持）";
        destroy();
        return false;
    }

    // wrap 之后图像默认「被用户持有」，必须先交还给 libplacebo 才能渲染。
    pl_vulkan_release_params rel = {};
    rel.tex = tex_;
    rel.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    rel.qf = VK_QUEUE_FAMILY_IGNORED;
    pl_vulkan_release_ex(ctx.gpu(), &rel);

    return true;
}

void VkVideoTexture::destroy()
{
    if (tex_) {
        // 只销毁包装，不销毁 VkImage 本身。
        pl_tex_destroy(ctx_ ? ctx_->gpu() : nullptr, &tex_);
        tex_ = nullptr;
    }
    if (ctx_) {
        if (image_ != VK_NULL_HANDLE)
            vkDestroyImage(ctx_->device(), image_, nullptr);
        if (memory_ != VK_NULL_HANDLE)
            vkFreeMemory(ctx_->device(), memory_, nullptr);
    }
    image_ = VK_NULL_HANDLE;
    memory_ = VK_NULL_HANDLE;
    ctx_ = nullptr;
}

} // namespace cpap::pipeline
