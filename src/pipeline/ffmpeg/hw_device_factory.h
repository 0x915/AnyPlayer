// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 用外部原生设备创建 FFmpeg 硬件设备上下文（平台实现）。
//
// 只有「解码设备 == 渲染设备」时，硬件帧才能被渲染器直接采样，否则必须拷回 CPU。
#pragma once

#include <string>

extern "C" {
#include <libavutil/buffer.h>
}

namespace cpap::pipeline {

/// hwType 为 AVHWDeviceType。成功时 *out 指向新建的 AVBufferRef（调用方 unref）。
bool createHwDeviceFromNative(int hwType, void* nativeDevice, AVBufferRef** out,
                              std::string* err);

} // namespace cpap::pipeline
