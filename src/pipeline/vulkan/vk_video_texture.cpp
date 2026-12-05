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

void imageBarrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to,
                  VkAccessFlags srcAccess, VkAccessFlags dstAccess, VkPipelineStageFlags srcStage,
                  VkPipelineStageFlags dstStage)
{
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    b.srcAccessMask = srcAccess;
    b.dstAccessMask = dstAccess;
    vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &b);
}

} // namespace

VkVideoTexture::~VkVideoTexture()
{
    destroy();
}

bool VkVideoTexture::createImage(VkFormat format, VkImage* image, VkDeviceMemory* memory,
                                 std::string* err)
{
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {uint32_t(width_), uint32_t(height_), 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT
                 | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(ctx_->device(), &info, nullptr, image) != VK_SUCCESS) {
        *err = "vkCreateImage 失败";
        return false;
    }

    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(ctx_->device(), *image, &req);
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = findMemoryType(ctx_->physicalDevice(), req.memoryTypeBits,
                                           VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(ctx_->device(), &alloc, nullptr, memory) != VK_SUCCESS
        || vkBindImageMemory(ctx_->device(), *image, *memory, 0) != VK_SUCCESS) {
        *err = "视频纹理内存分配失败";
        return false;
    }
    return true;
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

    if (!createImage(format_, &video_, &videoMemory_, err)
        || !createImage(format_, &display_, &displayMemory_, err)) {
        destroy();
        return false;
    }

    pl_vulkan_wrap_params wrap = {};
    wrap.image = video_;
    wrap.width = width;
    wrap.height = height;
    wrap.format = format_;
    wrap.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT
                 | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    tex_ = pl_vulkan_wrap(ctx.gpu(), &wrap);
    if (!tex_) {
        *err = "pl_vulkan_wrap 失败";
        destroy();
        return false;
    }

    // wrap 后图像默认「被用户持有」，必须交还 libplacebo 才能渲染。
    pl_vulkan_release_params rel = {};
    rel.tex = tex_;
    rel.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    rel.qf = VK_QUEUE_FAMILY_IGNORED;
    pl_vulkan_release_ex(ctx.gpu(), &rel);
    return true;
}

bool VkVideoTexture::copyToDisplay(std::string* err)
{
    if (!ctx_ || video_ == VK_NULL_HANDLE || display_ == VK_NULL_HANDLE)
        return false;

    // 让 libplacebo 把 videoImage 转到 TRANSFER_SRC 并交出控制权
    //（它内部知道真实布局，我们不去猜）。
    pl_vulkan_hold_params hold = {};
    hold.tex = tex_;
    hold.layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    hold.qf = VK_QUEUE_FAMILY_IGNORED;
    if (!pl_vulkan_hold_ex(ctx_->gpu(), &hold)) {
        *err = "pl_vulkan_hold_ex 失败";
        return false;
    }

    bool ok = true;
    {
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.queueFamilyIndex = ctx_->graphicsQueueFamily();
        poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        VkCommandPool pool = VK_NULL_HANDLE;
        vkCreateCommandPool(ctx_->device(), &poolInfo, nullptr, &pool);
        VkCommandBufferAllocateInfo cmdInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cmdInfo.commandPool = pool;
        cmdInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cmdInfo.commandBufferCount = 1;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        vkAllocateCommandBuffers(ctx_->device(), &cmdInfo, &cmd);

        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(cmd, &begin);

        imageBarrier(cmd, display_, VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);

        VkImageCopy region{};
        region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.extent = {uint32_t(width_), uint32_t(height_), 1};
        vkCmdCopyImage(cmd, video_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, display_,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

        imageBarrier(cmd, display_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                     VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                     VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        vkEndCommandBuffer(cmd);

        VkQueue queue = VK_NULL_HANDLE;
        vkGetDeviceQueue(ctx_->device(), ctx_->graphicsQueueFamily(), 0, &queue);
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cmd;
        if (vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE) != VK_SUCCESS
            || vkQueueWaitIdle(queue) != VK_SUCCESS) {
            *err = "视频纹理拷贝提交失败";
            ok = false;
        }
        vkFreeCommandBuffers(ctx_->device(), pool, 1, &cmd);
        vkDestroyCommandPool(ctx_->device(), pool, nullptr);
    }

    // 交还 libplacebo（下一帧继续渲染到它）。
    pl_vulkan_release_params rel = {};
    rel.tex = tex_;
    rel.layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    rel.qf = VK_QUEUE_FAMILY_IGNORED;
    pl_vulkan_release_ex(ctx_->gpu(), &rel);
    return ok;
}

void VkVideoTexture::destroy()
{
    if (tex_) {
        pl_tex_destroy(ctx_ ? ctx_->gpu() : nullptr, &tex_);
        tex_ = nullptr;
    }
    if (ctx_) {
        if (video_ != VK_NULL_HANDLE)
            vkDestroyImage(ctx_->device(), video_, nullptr);
        if (videoMemory_ != VK_NULL_HANDLE)
            vkFreeMemory(ctx_->device(), videoMemory_, nullptr);
        if (display_ != VK_NULL_HANDLE)
            vkDestroyImage(ctx_->device(), display_, nullptr);
        if (displayMemory_ != VK_NULL_HANDLE)
            vkFreeMemory(ctx_->device(), displayMemory_, nullptr);
    }
    video_ = display_ = VK_NULL_HANDLE;
    videoMemory_ = displayMemory_ = VK_NULL_HANDLE;
    ctx_ = nullptr;
}

} // namespace cpap::pipeline
