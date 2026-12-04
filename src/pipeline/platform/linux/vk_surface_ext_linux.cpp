// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/vulkan/vk_surface.h"

namespace cpap::pipeline {

const char* platformVulkanSurfaceExtension()
{
    // Vulkan 本身没有通用的 Linux surface：优先 Wayland，X11 作为运行时备选。
    return "VK_KHR_wayland_surface";
}

} // namespace cpap::pipeline
