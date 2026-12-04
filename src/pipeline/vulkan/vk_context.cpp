// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/vulkan/vk_context.h"

#include <cstdio>
#include <vector>

#include <vulkan/vulkan.h>

#include "pipeline/vulkan/vk_surface.h"

namespace cpap::pipeline {

namespace {

} // namespace

void VkContext::logTrampoline(void* priv, pl_log_level level, const char* msg)
{
    auto* self = static_cast<VkContext*>(priv);
    if (self && self->logCallback_)
        self->logCallback_(self->logPriv_, int(level), msg);
}

VkContext::~VkContext()
{
    destroy();
}

bool VkContext::create(const VkContextOptions& opts, std::string* err)
{
    destroy();

    logCallback_ = opts.logCallback;
    logPriv_ = opts.logPriv;

    pl_log_params logParams = pl_log_default_params;
    logParams.log_level = PL_LOG_INFO;
    if (opts.logCallback) {
        // 回调生命周期必须覆盖 pl_log：priv 指向本对象，而不是栈上的临时结构。
        logParams.log_priv = this;
        logParams.log_cb = &VkContext::logTrampoline;
    }

    log_ = pl_log_create(PL_API_VER, &logParams);
    if (!log_) {
        if (err)
            *err = "无法创建 libplacebo 日志上下文";
        return false;
    }

    // 与 Qt 共享 VkInstance 时必须开启 surface 相关扩展，否则 Qt 建不了交换链。
    const char* instanceExts[3] = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        platformVulkanSurfaceExtension(),
        VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME,
    };
    pl_vk_inst_params instParams = pl_vk_inst_default_params;
    instParams.get_proc_addr = vkGetInstanceProcAddr;
    if (opts.shareWithQt) {
        instParams.extensions = instanceExts;
        instParams.num_extensions = 2;
        if (opts.swapchainColorspace) {
            instParams.opt_extensions = &instanceExts[2];
            instParams.num_opt_extensions = 1;
        }
    } else if (opts.swapchainColorspace) {
        instParams.opt_extensions = &instanceExts[2];
        instParams.num_opt_extensions = 1;
    }

    const char* deviceExts[1] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkPhysicalDeviceFeatures2 features{};
    features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    // Qt Quick 的 Vulkan RHI 会直接使用这个设备，需要交换链与常用特性。
    features.features.samplerAnisotropy = VK_TRUE;
    features.features.independentBlend = VK_TRUE;
    features.features.fillModeNonSolid = VK_TRUE;

    pl_vulkan_params params = pl_vulkan_default_params;
    params.get_proc_addr = vkGetInstanceProcAddr;
    params.instance_params = &instParams;
    params.allow_software = opts.allowSoftware;
    params.queue_count = 1;
    if (opts.shareWithQt) {
        params.extensions = deviceExts;
        params.num_extensions = 1;
        params.features = &features;
    }
    if (!opts.deviceName.empty())
        params.device_name = opts.deviceName.c_str();

    vulkan_ = pl_vulkan_create(log_, &params);
    if (!vulkan_) {
        if (err)
            *err = "无法创建 Vulkan 设备（驱动缺失或版本过低？）";
        pl_log_destroy(&log_);
        return false;
    }

    gpu_ = vulkan_->gpu;

    char version[64] = {0};
    std::snprintf(version, sizeof(version), "Vulkan %u.%u.%u",
                  VK_API_VERSION_MAJOR(vulkan_->api_version),
                  VK_API_VERSION_MINOR(vulkan_->api_version),
                  VK_API_VERSION_PATCH(vulkan_->api_version));
    apiVersion_ = version;

    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(vulkan_->phys_device, &props);
    deviceName_ = props.deviceName;

    swapchainColorspace_ = false;
    for (int i = 0; i < vulkan_->num_extensions; i++) {
        if (vulkan_->extensions[i]
            && std::string(vulkan_->extensions[i]) == VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME) {
            swapchainColorspace_ = true;
            break;
        }
    }

    graphicsQueueFamily_ = vulkan_->queue_graphics.index;

    return true;
}

VkInstance VkContext::instance() const
{
    return vulkan_ ? vulkan_->instance : VK_NULL_HANDLE;
}

VkPhysicalDevice VkContext::physicalDevice() const
{
    return vulkan_ ? vulkan_->phys_device : VK_NULL_HANDLE;
}

VkDevice VkContext::device() const
{
    return vulkan_ ? vulkan_->device : VK_NULL_HANDLE;
}

uint32_t VkContext::graphicsQueueFamily() const
{
    return graphicsQueueFamily_;
}

void VkContext::destroy()
{
    // pl_gpu 由 pl_vulkan 拥有，销毁 pl_vulkan 即可。
    if (vulkan_) {
        pl_vulkan_destroy(&vulkan_);
        vulkan_ = nullptr;
        gpu_ = nullptr;
    }
    if (log_) {
        pl_log_destroy(&log_);
        log_ = nullptr;
    }
    deviceName_.clear();
    apiVersion_.clear();
    swapchainColorspace_ = false;
}

std::string VkContext::detail() const
{
    std::string out = deviceName_.empty() ? "无 Vulkan 设备" : deviceName_;
    if (!apiVersion_.empty())
        out += " / " + apiVersion_;
    if (swapchainColorspace_)
        out += " / swapchain-colorspace";
    return out;
}

} // namespace cpap::pipeline
