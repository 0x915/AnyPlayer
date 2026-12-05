// SPDX-License-Identifier: LGPL-2.1-or-later
// 非 Windows：暂不支持用外部原生设备创建 FFmpeg 硬件设备（调用方会回落）。
#include "pipeline/ffmpeg/hw_device_factory.h"

namespace cpap::pipeline {

bool createHwDeviceFromNative(int, void*, AVBufferRef** out, std::string* err)
{
    if (err)
        *err = "该平台暂不支持外部硬件设备";
    if (out)
        *out = nullptr;
    return false;
}

} // namespace cpap::pipeline
