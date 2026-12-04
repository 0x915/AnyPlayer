// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 平台垫片 · Android 首选 hwaccel = mediacodec。
// （S4 之前不参与 Windows 构建；先占位保证三平台结构一致。）
#include "pipeline/ffmpeg/hw_preference.h"

namespace cpap::pipeline::ffmpeg {

PlatformHw platformPreferredHw()
{
    return PlatformHw::MediaCodec;
}

const char* platformHwTag(PlatformHw hw)
{
    switch (hw) {
    case PlatformHw::D3D11Va: return "d3d11va";
    case PlatformHw::MediaCodec: return "mediacodec";
    case PlatformHw::Vaapi: return "vaapi";
    case PlatformHw::None: break;
    }
    return "software";
}

} // namespace cpap::pipeline::ffmpeg
