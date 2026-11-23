// SPDX-License-Identifier: LGPL-2.1-or-later
#include "android_vulkan.h"

#include <QLibrary>

#include <vulkan/vulkan.h>

namespace cpap {

bool androidVulkanAvailable() {
    QLibrary lib(QStringLiteral("vulkan"));
    if (!lib.load()) return false;

    using CreateInstanceFn = VkResult (*)(const VkInstanceCreateInfo*,
                                          const VkAllocationCallbacks*, VkInstance*);
    using EnumerateFn = VkResult (*)(VkInstance, uint32_t*, VkPhysicalDevice*);
    using DestroyFn = void (*)(VkInstance, const VkAllocationCallbacks*);

    auto create = reinterpret_cast<CreateInstanceFn>(lib.resolve("vkCreateInstance"));
    auto enumerate = reinterpret_cast<EnumerateFn>(lib.resolve("vkEnumeratePhysicalDevices"));
    auto destroy = reinterpret_cast<DestroyFn>(lib.resolve("vkDestroyInstance"));
    if (!create || !enumerate || !destroy) return false;

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "cpAnyPlayer";
    app.apiVersion = VK_API_VERSION_1_1;

    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;

    VkInstance instance = VK_NULL_HANDLE;
    if (create(&info, nullptr, &instance) != VK_SUCCESS || instance == VK_NULL_HANDLE)
        return false;

    uint32_t count = 0;
    const VkResult rc = enumerate(instance, &count, nullptr);
    destroy(instance, nullptr);
    return rc == VK_SUCCESS && count > 0;
}

} // namespace cpap
