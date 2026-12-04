// SPDX-License-Identifier: LGPL-2.1-or-later
//
// S2 核心验证：Qt Quick 场景图能否跑在**我们自己创建的 VkInstance / VkDevice** 上，
// 并把渲染结果读回做像素断言（S6 的 offscreen 基线也复用这套流程）。
//
// 实测结论：
//   · QQuickRenderControl + Vulkan 时 Qt 不自建实例 → 必须 QVulkanInstance::setVkInstance()
//   · 设备经 QQuickGraphicsDevice::fromDeviceObjects() 交给 Qt 后，QRhi 直接用我们的队列
//   · 离屏渲染需要显式 renderTarget（QQuickRenderTarget::fromVulkanImage）
// 必须先包含 vulkan.h：libplacebo 在未启用 vk-proc-addr 时会定义 VK_NO_PROTOTYPES，
// 之后再有 include 就只剩类型没有函数原型了。
#include <vulkan/vulkan.h>

#include <QGuiApplication>
#include <QImage>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QQuickGraphicsDevice>
#include <QVulkanInstance>

#include <cstdio>
#include <string>

#include "pipeline/vulkan/vk_context.h"

#include <libplacebo/renderer.h>
#include <libplacebo/colorspace.h>

namespace {

bool near(const QColor& c, int r, int g, int b, int tol = 12)
{
    return std::abs(c.red() - r) <= tol && std::abs(c.green() - g) <= tol
           && std::abs(c.blue() - b) <= tol;
}

/// 离屏渲染目标 + 读回（只用我们自己的 VkDevice，不需要外部内存）。
class OffscreenTarget {
public:
    bool create(VkDevice device, VkPhysicalDevice phys, uint32_t queueFamily, int w, int h,
                std::string* err);
    void destroy();
    QQuickRenderTarget quickTarget() const;
    bool readback(QImage* out, std::string* err);

private:
    VkDevice device_ = VK_NULL_HANDLE;
    VkPhysicalDevice phys_ = VK_NULL_HANDLE;
    uint32_t queueFamily_ = 0;
    VkImage image_ = VK_NULL_HANDLE;
    VkDeviceMemory memory_ = VK_NULL_HANDLE;
    int width_ = 0;
    int height_ = 0;
};

bool OffscreenTarget::create(VkDevice device, VkPhysicalDevice phys, uint32_t queueFamily,
                             int w, int h, std::string* err)
{
    device_ = device;
    phys_ = phys;
    queueFamily_ = queueFamily;
    width_ = w;
    height_ = h;

    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = VK_FORMAT_R8G8B8A8_UNORM;
    info.extent = {uint32_t(w), uint32_t(h), 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(device_, &info, nullptr, &image_) != VK_SUCCESS) {
        *err = "vkCreateImage 失败";
        return false;
    }

    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(device_, image_, &req);

    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(phys_, &props);
    uint32_t type = 0;
    for (uint32_t i = 0; i < props.memoryTypeCount; i++) {
        if ((req.memoryTypeBits & (1u << i))
            && (props.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
            type = i;
            break;
        }
    }

    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = type;
    if (vkAllocateMemory(device_, &alloc, nullptr, &memory_) != VK_SUCCESS
        || vkBindImageMemory(device_, image_, memory_, 0) != VK_SUCCESS) {
        *err = "图像内存分配失败";
        return false;
    }
    return true;
}

void OffscreenTarget::destroy()
{
    if (device_ == VK_NULL_HANDLE)
        return;
    if (image_)
        vkDestroyImage(device_, image_, nullptr);
    if (memory_)
        vkFreeMemory(device_, memory_, nullptr);
    image_ = VK_NULL_HANDLE;
    memory_ = VK_NULL_HANDLE;
}

QQuickRenderTarget OffscreenTarget::quickTarget() const
{
    return QQuickRenderTarget::fromVulkanImage(
        image_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_FORMAT_R8G8B8A8_UNORM,
        QSize(width_, height_));
}

bool OffscreenTarget::readback(QImage* out, std::string* err)
{
    VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    poolInfo.queueFamilyIndex = queueFamily_;
    poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    VkCommandPool pool = VK_NULL_HANDLE;
    if (vkCreateCommandPool(device_, &poolInfo, nullptr, &pool) != VK_SUCCESS) {
        *err = "vkCreateCommandPool 失败";
        return false;
    }
    VkCommandBufferAllocateInfo cmdInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cmdInfo.commandPool = pool;
    cmdInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cmdInfo.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    vkAllocateCommandBuffers(device_, &cmdInfo, &cmd);

    const VkDeviceSize size = VkDeviceSize(width_) * height_ * 4;
    VkBufferCreateInfo bufInfo{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bufInfo.size = size;
    bufInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bufInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkBuffer buffer = VK_NULL_HANDLE;
    vkCreateBuffer(device_, &bufInfo, nullptr, &buffer);

    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(device_, buffer, &req);
    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(phys_, &props);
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
    VkDeviceMemory bufferMemory = VK_NULL_HANDLE;
    vkAllocateMemory(device_, &alloc, nullptr, &bufferMemory);
    vkBindBufferMemory(device_, buffer, bufferMemory, 0);

    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &begin);

    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image_;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);

    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {uint32_t(width_), uint32_t(height_), 1};
    vkCmdCopyImageToBuffer(cmd, image_, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region);
    vkEndCommandBuffer(cmd);

    VkQueue queue = VK_NULL_HANDLE;
    vkGetDeviceQueue(device_, queueFamily_, 0, &queue);
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE);
    vkQueueWaitIdle(queue);

    void* mapped = nullptr;
    vkMapMemory(device_, bufferMemory, 0, size, 0, &mapped);
    const QImage img(reinterpret_cast<const uchar*>(mapped), width_, height_, width_ * 4,
                     QImage::Format_RGBA8888);
    *out = img.copy();

    vkUnmapMemory(device_, bufferMemory);
    vkFreeMemory(device_, bufferMemory, nullptr);
    vkDestroyBuffer(device_, buffer, nullptr);
    vkFreeCommandBuffers(device_, pool, 1, &cmd);
    vkDestroyCommandPool(device_, pool, nullptr);
    return true;
}

} // namespace

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    qputenv("QSG_RHI_BACKEND", "vulkan");
    qputenv("QT_ASSUME_STDERR_HAS_CONSOLE", "1");

    QGuiApplication app(argc, argv);
    const QString outPath = argc > 1 ? QString::fromLocal8Bit(argv[1])
                                     : QStringLiteral("qt_vk_share.png");

    cpap::pipeline::VkContextOptions opts;
    opts.shareWithQt = true;
    cpap::pipeline::VkContext vk;
    std::string err;
    if (!vk.create(opts, &err)) {
        std::fprintf(stderr, "创建 Vulkan 设备失败: %s\n", err.c_str());
        return 1;
    }
    std::printf("设备: %s\n", vk.detail().c_str());

    // 声明顺序决定析构顺序：Qt 的实例包装必须晚于 window 析构。
    QVulkanInstance qtVulkan;
    qtVulkan.setVkInstance(vk.instance());
    if (!qtVulkan.create()) {
        std::fprintf(stderr, "QVulkanInstance::create() 失败\n");
        return 2;
    }

    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.setVulkanInstance(&qtVulkan);
    window.setGraphicsDevice(QQuickGraphicsDevice::fromDeviceObjects(
        vk.physicalDevice(), vk.device(), vk.graphicsQueueFamily(), vk.graphicsQueueIndex()));

    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
import QtQuick

Item {
    Rectangle {
        anchors.fill: parent
        color: "#FF0060C0"
    }
    Rectangle {
        x: 60; y: 40
        width: 200; height: 80
        radius: 10
        color: "#FFFFFFFF"
    }
}
)", QUrl("qrc:/share_test.qml"));

    auto* root = qobject_cast<QQuickItem*>(component.create());
    if (!root) {
        std::fprintf(stderr, "QML 创建失败: %s\n",
                     component.errorString().toLocal8Bit().constData());
        return 3;
    }
    root->setParentItem(window.contentItem());
    root->setSize(QSizeF(400, 300));
    window.resize(400, 300);
    window.setColor(Qt::black);

    if (!renderControl.initialize()) {
        std::fprintf(stderr, "QQuickRenderControl::initialize() 失败\n");
        return 4;
    }

    OffscreenTarget target;
    if (!target.create(vk.device(), vk.physicalDevice(), vk.graphicsQueueFamily(), 400, 300, &err)) {
        std::fprintf(stderr, "离屏目标创建失败: %s\n", err.c_str());
        return 5;
    }
    window.setRenderTarget(target.quickTarget());

    renderControl.polishItems();
    renderControl.beginFrame();
    renderControl.sync();
    renderControl.render();
    renderControl.endFrame();

    QImage image;
    if (!target.readback(&image, &err)) {
        std::fprintf(stderr, "读回失败: %s\n", err.c_str());
        return 6;
    }

    const QColor base = image.pixelColor(10, 10);
    const QColor overlay = image.pixelColor(160, 80);
    std::printf("底色像素: #%02X%02X%02X  浮层像素: #%02X%02X%02X\n", base.red(), base.green(),
                base.blue(), overlay.red(), overlay.green(), overlay.blue());
    const bool saved = image.save(outPath);
    std::printf("截图: %s %s\n", outPath.toLocal8Bit().constData(), saved ? "已保存" : "保存失败");

    const bool ok = near(base, 0x00, 0x60, 0xC0) && near(overlay, 0xFF, 0xFF, 0xFF) && saved;
    std::printf("%s\n", ok ? "结果: 通过（Qt 场景图跑在我们的 VkDevice 上，浮层可叠加）"
                           : "结果: 失败（像素不符合预期）");

    renderControl.invalidate();
    target.destroy();
    return ok ? 0 : 7;
}



