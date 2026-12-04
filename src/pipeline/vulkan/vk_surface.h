// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 平台 Vulkan surface 扩展名（与 Qt 共享 VkInstance 时必须一并开启，
// 否则 Qt 无法创建交换链）。每个平台一份 .cpp，业务层零平台宏。
#pragma once

namespace cpap::pipeline {

const char* platformVulkanSurfaceExtension();

} // namespace cpap::pipeline
