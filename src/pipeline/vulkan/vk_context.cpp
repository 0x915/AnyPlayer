// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/vulkan/vk_context.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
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

VkPhysicalDevice VkContext::pickPhysicalDevice(VkInstance instance,
                                               const VkContextOptions& opts,
                                               std::string* err)
{
    uint32_t count = 0;
    if (vkEnumeratePhysicalDevices(instance, &count, nullptr) != VK_SUCCESS || count == 0) {
        if (err)
            *err = "没有可用的 Vulkan 物理设备";
        return VK_NULL_HANDLE;
    }

    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(instance, &count, devices.data());

    // 选择策略：CPAP_GPU=integrated|discrete|<名称片段>；默认 auto。
    const char* env = std::getenv("CPAP_GPU");
    const std::string prefer = env ? env : "auto";

    auto typeRank = [&opts](VkPhysicalDeviceType type) {
        // 默认 auto：优先核显（显示输出通常在核显上，便于与 Qt 的 D3D11 零拷贝）。
        if (type == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU)
            return 0;
        if (type == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
            return 1;
        if (type == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU)
            return 2;
        if (opts.allowSoftware)
            return 3;  // CPU / other
        return 99;     // 软实现：不允许则排在最后
    };

    VkPhysicalDevice best = VK_NULL_HANDLE;
    int bestRank = 999;
    for (VkPhysicalDevice dev : devices) {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(dev, &props);

        int rank = 0;
        if (prefer == "integrated")
            rank = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 0 : 50;
        else if (prefer == "discrete")
            rank = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 0 : 50;
        else if (prefer != "auto")
            rank = std::string(props.deviceName).find(prefer) != std::string::npos ? 0 : 50;
        else
            rank = typeRank(props.deviceType);

        if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU && !opts.allowSoftware)
            rank = 999;

        if (rank < bestRank) {
            bestRank = rank;
            best = dev;
        }
    }
    return best;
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

    // ---- 我们自己建实例，以便按类型挑选 GPU（默认优先核显：显示输出多挂在核显上，
    //      同一块 GPU 才能与 Qt 的 D3D11 设备零拷贝共享）----
    vkInst_ = pl_vk_inst_create(log_, &instParams);
    if (!vkInst_) {
        if (err)
            *err = "无法创建 Vulkan 实例";
        pl_log_destroy(&log_);
        return false;
    }
    params.instance = vkInst_->instance;
    params.instance_params = nullptr;

    VkPhysicalDevice chosen = VK_NULL_HANDLE;
    if (!opts.deviceName.empty()) {
        params.device_name = opts.deviceName.c_str();
    } else if ((chosen = pickPhysicalDevice(params.instance, opts, err)) != VK_NULL_HANDLE) {
        params.device = chosen;
    } else if (err && !err->empty()) {
        pl_vk_inst_destroy(&vkInst_);
        pl_log_destroy(&log_);
        return false;
    }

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

    // 记录 LUID：同一块 GPU 才能共享 D3D11 纹理。
    VkPhysicalDeviceIDProperties idProps{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
    VkPhysicalDeviceProperties2 props2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    props2.pNext = &idProps;
    vkGetPhysicalDeviceProperties2(vulkan_->phys_device, &props2);
    deviceLuid_ = 0;
    static_assert(VK_LUID_SIZE == 8, "LUID 长度");
    std::memcpy(&deviceLuid_, idProps.deviceLUID, sizeof(deviceLuid_));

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

void VkContext::finish()
{
    if (gpu_)
        pl_gpu_finish(gpu_);
}

void VkContext::destroy()
{
    // pl_gpu 由 pl_vulkan 拥有，销毁 pl_vulkan 即可。
    if (vulkan_) {
        pl_vulkan_destroy(&vulkan_);
        vulkan_ = nullptr;
        gpu_ = nullptr;
    }
    if (vkInst_) {
        pl_vk_inst_destroy(&vkInst_);
        vkInst_ = nullptr;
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


