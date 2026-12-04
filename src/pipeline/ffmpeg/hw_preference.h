// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 平台首选硬件解码类型（doc/17 §6.1 的探测链第二级）。
//
// 这里刻意只有「枚举 + 两个常量函数」，每个平台一份 .cpp，
// 于是业务代码里不需要任何平台宏判断。
#pragma once

namespace cpap::pipeline::ffmpeg {

enum class PlatformHw {
    None = 0,
    D3D11Va,   ///< Windows (FFmpeg AV_HWDEVICE_TYPE_D3D11VA)
    MediaCodec,///< Android (AV_HWDEVICE_TYPE_MEDIACODEC)
    Vaapi,     ///< Linux (AV_HWDEVICE_TYPE_VAAPI)
};

/// 当前平台的首选 hwaccel；实现位于 src/pipeline/platform/<os>/。
PlatformHw platformPreferredHw();

/// 平台标签（日志 / 能力摘要用）。
const char* platformHwTag(PlatformHw hw);

} // namespace cpap::pipeline::ffmpeg
