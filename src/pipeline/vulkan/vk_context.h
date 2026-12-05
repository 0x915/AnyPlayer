// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Vulkan 设备上下文（跨平台，无平台 API）。
//
// 说明：这里由我们创建 VkInstance / VkDevice，然后交给 libplacebo 复用
//（pl_vulkan_create 允许外部实例）。S2 起同一个 VkDevice 会再交给
// QQuickGraphicsDevice::fromDeviceObjects()，让 Qt 场景图与渲染器共享设备。
#pragma once

#include <string>

#include <libplacebo/log.h>

#include "cpap/pipeline/gpu_context.h"
#include <libplacebo/vulkan.h>

namespace cpap::pipeline {

struct VkContextOptions {
    /// 开启 VK_EXT_swapchain_colorspace（HDR10 / scRGB 输出探测，S3 使用）
    bool swapchainColorspace = true;
    /// 与 Qt Quick 共享设备：启用 VK_KHR_swapchain 与 QRhi 需要的基础特性
    bool shareWithQt = false;
    /// 允许软件 Vulkan 实现（lavapipe）；默认关闭，仅测试用
    bool allowSoftware = false;
    /// 指定物理设备名（空 = 自动选最强的那块）
    std::string deviceName;
    /// 日志回调（可选）：libplacebo 的 info/warn 输出
    void (*logCallback)(void* priv, int level, const char* msg) = nullptr;
    void* logPriv = nullptr;
};

class VkContext final : public GpuContext {
public:
    VkContext() = default;
    ~VkContext();

    VkContext(const VkContext&) = delete;
    VkContext& operator=(const VkContext&) = delete;

    bool create(const VkContextOptions& opts, std::string* err);
    void destroy();

    bool valid() const override { return gpu_ != nullptr; }
    pl_log log() const override { return log_; }
    pl_gpu gpu() const override { return gpu_; }
    pl_vulkan vulkan() const { return vulkan_; }

    /// 该 Vulkan 设备的 LUID（用于在同一块 GPU 上创建 D3D11 设备）。
    unsigned long long deviceLuid() const { return deviceLuid_; }

    /// 等待 GPU 完成所有工作（跨 API 交接前的同步点；不做 CPU 拷贝）。
    void finish() override;

    /// 交给 Qt 共享用的原生句柄（QQuickGraphicsDevice::fromDeviceObjects）。
    VkInstance instance() const;
    VkPhysicalDevice physicalDevice() const;
    VkDevice device() const;
    uint32_t graphicsQueueFamily() const;
    uint32_t graphicsQueueIndex() const { return 0; }

    const std::string& deviceName() const { return deviceName_; }
    const std::string& apiVersion() const { return apiVersion_; }
    bool hasSwapchainColorspace() const { return swapchainColorspace_; }

    /// "NVIDIA GeForce RTX 4070 / Vulkan 1.3.280 / swapchain-colorspace"
    std::string detail() const;

private:
    static void logTrampoline(void* priv, pl_log_level level, const char* msg);
    static VkPhysicalDevice pickPhysicalDevice(VkInstance instance,
                                               const VkContextOptions& opts, std::string* err);

    pl_log log_ = nullptr;
    pl_vk_inst vkInst_ = nullptr;
    pl_vulkan vulkan_ = nullptr;
    pl_gpu gpu_ = nullptr;
    std::string deviceName_;
    std::string apiVersion_;
    bool swapchainColorspace_ = false;
    uint32_t graphicsQueueFamily_ = 0;
    unsigned long long deviceLuid_ = 0;
    void (*logCallback_)(void* priv, int level, const char* msg) = nullptr;
    void* logPriv_ = nullptr;
};

} // namespace cpap::pipeline

