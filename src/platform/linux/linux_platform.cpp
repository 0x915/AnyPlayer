// SPDX-License-Identifier: LGPL-2.1-or-later
#include "linux_platform.h"

#include "../readback/readback_video_output.h"

namespace cpap {

void LinuxPlatform::registerQmlTypes() {
    registerReadbackVideoOutputItem();
}

std::unique_ptr<Platform> createPlatform() {
    return std::make_unique<LinuxPlatform>();
}

} // namespace cpap
