// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 平台垫片 · Windows 首选 hwaccel = d3d11va（AV_HWDEVICE_TYPE_D3D11VA）。
#include "pipeline/ffmpeg/hw_preference.h"

namespace cpap::pipeline::ffmpeg {

PlatformHw platformPreferredHw()
{
    return PlatformHw::D3D11Va;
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
