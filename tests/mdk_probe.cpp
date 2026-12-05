// SPDX-License-Identifier: LGPL-2.1-or-later
//
// MDK 可行性验证（可选后端的探针，不进默认构建）。
//
// 目的：确认「MDK 渲染进我们的 VkImage」这条链成立——这是 MDK 用作
// HDR + UI 叠加方案（Qt6 RHI）的前提：
//   mdk::Player + VulkanRenderAPI{ 我们的 VkDevice, rt = 我们的 VkImage }
//   → renderVideo() → 读回像素断言
#include <QImage>

#include <cstdio>
#include <string>

#include <vulkan/vulkan.h>

#include <mdk/Player.h>

#include "pipeline/vulkan/vk_context.h"
#include "pipeline/vulkan/vk_video_texture.h"

namespace {

bool readPixel(cpap::pipeline::VkContext& vk, VkImage image, VkImageLayout layout, int w, int h,
               QImage* out)
{
    VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    poolInfo.queueFamilyIndex = vk.graphicsQueueFamily();
    poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    VkCommandPool pool = VK_NULL_HANDLE;
    vkCreateCommandPool(vk.device(), &poolInfo, nullptr, &pool);

    VkCommandBufferAllocateInfo cmdInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cmdInfo.commandPool = pool;
    cmdInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cmdInfo.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    vkAllocateCommandBuffers(vk.device(), &cmdInfo, &cmd);

    const VkDeviceSize size = VkDeviceSize(w) * h * 4;
    VkBufferCreateInfo bufInfo{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bufInfo.size = size;
    bufInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer buffer = VK_NULL_HANDLE;
    vkCreateBuffer(vk.device(), &bufInfo, nullptr, &buffer);

    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(vk.device(), buffer, &req);
    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(vk.physicalDevice(), &props);
    const VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
                                       | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    uint32_t type = 0;
    for (uint32_t i = 0; i < props.memoryTypeCount; i++) {
        if ((req.memoryTypeBits & (1u << i)) && (props.memoryTypes[i].propertyFlags & want) == want) {
            type = i;
            break;
        }
    }
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = type;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    vkAllocateMemory(vk.device(), &alloc, nullptr, &memory);
    vkBindBufferMemory(vk.device(), buffer, memory, 0);

    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &begin);

    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.oldLayout = layout;
    b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    b.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
    b.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                         0, nullptr, 0, nullptr, 1, &b);

    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {uint32_t(w), uint32_t(h), 1};
    vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region);
    vkEndCommandBuffer(cmd);

    VkQueue queue = VK_NULL_HANDLE;
    vkGetDeviceQueue(vk.device(), vk.graphicsQueueFamily(), 0, &queue);
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE);
    vkQueueWaitIdle(queue);

    void* mapped = nullptr;
    vkMapMemory(vk.device(), memory, 0, size, 0, &mapped);
    const QImage img(reinterpret_cast<const uchar*>(mapped), w, h, w * 4, QImage::Format_RGBA8888);
    *out = img.copy();
    vkUnmapMemory(vk.device(), memory);

    vkFreeMemory(vk.device(), memory, nullptr);
    vkDestroyBuffer(vk.device(), buffer, nullptr);
    vkFreeCommandBuffers(vk.device(), pool, 1, &cmd);
    vkDestroyCommandPool(vk.device(), pool, nullptr);
    return true;
}

} // namespace

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const std::string input = argc > 1 ? argv[1] : "samples/sample.mp4";
    const QString outPath = argc > 2 ? QString::fromLocal8Bit(argv[2]) : QStringLiteral("mdk.png");

    cpap::pipeline::VkContextOptions opts;
    cpap::pipeline::VkContext vk;
    std::string err;
    if (!vk.create(opts, &err)) {
        std::fprintf(stderr, "Vulkan 设备创建失败: %s\n", err.c_str());
        return 1;
    }
    std::printf("设备: %s\n", vk.detail().c_str());

    // 目标图：SDR RGBA8，与 Qt 采样用的格式一致。
    cpap::pipeline::VkVideoTexture target;
    if (!target.create(vk, 1280, 720, cpap::pipeline::OutputColorSpace::SdrRec709, &err)) {
        std::fprintf(stderr, "目标图创建失败: %s\n", err.c_str());
        return 1;
    }

    std::printf("[dbg] target ok");
    mdk::Player player;
    mdk::VulkanRenderAPI api;
    api.instance = vk.instance();
    api.phy_device = vk.physicalDevice();
    api.device = vk.device();
    {
        VkQueue q = VK_NULL_HANDLE;
        vkGetDeviceQueue(vk.device(), vk.graphicsQueueFamily(), 0, &q);
        api.graphics_queue = q;
    }
    api.rt = target.displayImage();  // MDK 离屏渲染目标 = 我们的 VkImage
    player.setRenderAPI(&api);
    std::printf("[dbg] setRenderAPI ok");

    player.setMedia(input.c_str());
    std::printf("[dbg] setMedia ok");
    player.setActiveTracks(mdk::MediaType::Video, {0});
    player.prepare(0, nullptr, mdk::SeekFlag::FromStart);
    std::printf("[dbg] prepare ok");
    player.setState(mdk::PlaybackState::Paused);
    const auto info = player.mediaInfo();
    if (!info.video.empty())
        std::printf("媒体: %dx%d\n", info.video[0].codec.width, info.video[0].codec.height);

    // 渲染一帧
    std::printf("[dbg] renderVideo...");
    if (!player.renderVideo()) {
        std::fprintf(stderr, "MDK renderVideo 失败\n");
        return 3;
    }

    // MDK 无 render_pass 时结束布局为 COLOR_ATTACHMENT_OPTIMAL
    QImage image;
    if (!readPixel(vk, target.displayImage(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 1280, 720,
                   &image)) {
        std::fprintf(stderr, "读回失败\n");
        return 4;
    }

    const QColor c = image.pixelColor(100, 100);
    std::printf("像素(100,100) = #%02X%02X%02X\n", c.red(), c.green(), c.blue());
    const bool saved = image.save(outPath);
    std::printf("截图: %s %s\n", outPath.toLocal8Bit().constData(), saved ? "已保存" : "保存失败");

    const bool ok = saved && !(c.red() == 0 && c.green() == 0 && c.blue() == 0);
    std::printf("%s\n", ok ? "结果: 通过（MDK 渲染进我们的 VkImage）"
                           : "结果: 失败（黑帧）");
    return ok ? 0 : 5;
}


