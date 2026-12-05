// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/ffmpeg/hw_device_factory.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <d3d11.h>

extern "C" {
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_d3d11va.h>
}

namespace cpap::pipeline {

bool createHwDeviceFromNative(int hwType, void* nativeDevice, AVBufferRef** out,
                              std::string* err)
{
    if (!out || !nativeDevice) {
        if (err)
            *err = "缺少设备参数";
        return false;
    }
    if (hwType != AV_HWDEVICE_TYPE_D3D11VA) {
        if (err)
            *err = "该平台不支持此硬件设备类型";
        return false;
    }

    AVBufferRef* ref = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA);
    if (!ref) {
        if (err)
            *err = "无法分配硬件设备上下文";
        return false;
    }

    auto* hwCtx = reinterpret_cast<AVHWDeviceContext*>(ref->data);
    auto* d3d = static_cast<AVD3D11VADeviceContext*>(hwCtx->hwctx);
    d3d->device = static_cast<ID3D11Device*>(nativeDevice);
    d3d->device->AddRef();

    const int rc = av_hwdevice_ctx_init(ref);
    if (rc < 0) {
        av_buffer_unref(&ref);
        if (err)
            *err = "初始化外部 D3D11 设备失败";
        return false;
    }
    *out = ref;
    return true;
}

} // namespace cpap::pipeline
