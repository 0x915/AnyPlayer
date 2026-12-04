// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/vulkan/vk_surface.h"

namespace cpap::pipeline {

const char* platformVulkanSurfaceExtension()
{
    return "VK_KHR_android_surface";
}

} // namespace cpap::pipeline
