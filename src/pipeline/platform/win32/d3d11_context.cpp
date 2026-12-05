// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/platform/win32/d3d11_context.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <d3d11.h>
#include <d3d11_1.h>
#include <dxgi1_6.h>

#include <cstdio>
#include <cstring>

namespace cpap::pipeline {

D3D11Context::D3D11Context() = default;

D3D11Context::~D3D11Context()
{
    destroy();
}

bool D3D11Context::create(bool preferIntegrated, std::string* err)
{
    destroy();

    pl_log_params logParams = pl_log_default_params;
    logParams.log_level = PL_LOG_WARN;
    log_ = pl_log_create(PL_API_VER, &logParams);
    if (!log_) {
        if (err)
            *err = "无法创建 libplacebo 日志上下文";
        return false;
    }

    // 选适配器：优先核显（显示输出在其上），否则默认。
    IDXGIFactory1* factory = nullptr;
    CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory));

    IDXGIAdapter1* chosen = nullptr;
    if (factory) {
        IDXGIAdapter1* fallback = nullptr;
        for (UINT i = 0;; ++i) {
            IDXGIAdapter1* candidate = nullptr;
            if (factory->EnumAdapters1(i, &candidate) == DXGI_ERROR_NOT_FOUND)
                break;
            DXGI_ADAPTER_DESC1 desc{};
            candidate->GetDesc1(&desc);
            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) {
                candidate->Release();
                continue;
            }
            // DXGI 没有直接暴露 deviceType；通过 Vulkan 式的启发式判断不可靠，
            // 这里用适配器描述里的厂商/类型线索：核显通常是 Intel/AMD 集显且显存较小。
            const bool likelyIntegrated =
                desc.DedicatedVideoMemory == 0
                || wcsstr(desc.Description, L"UHD") || wcsstr(desc.Description, L"Iris")
                || wcsstr(desc.Description, L"Vega") || wcsstr(desc.Description, L"Radeon(TM) Graphics");

            if (preferIntegrated ? likelyIntegrated : !likelyIntegrated) {
                chosen = candidate;
                integrated_ = likelyIntegrated;
                char name[256] = {0};
                WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, 255, nullptr, nullptr);
                adapterName_ = name;
                break;
            }
            if (!fallback)
                fallback = candidate;
            else
                candidate->Release();
        }
        if (!chosen && fallback) {
            DXGI_ADAPTER_DESC1 desc{};
            fallback->GetDesc1(&desc);
            char name[256] = {0};
            WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, 255, nullptr, nullptr);
            adapterName_ = name;
            chosen = fallback;
        }
        factory->Release();
    }

    D3D_FEATURE_LEVEL level{};
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    HRESULT hr = D3D11CreateDevice(chosen,
                                    chosen ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE,
                                    nullptr, flags, nullptr, 0, D3D11_SDK_VERSION,
                                    reinterpret_cast<ID3D11Device**>(&device_), &level,
                                    reinterpret_cast<ID3D11DeviceContext**>(&context_));
    if (chosen)
        chosen->Release();
    if (FAILED(hr)) {
        std::fprintf(stderr, "[d3d11] D3D11CreateDevice 失败: 0x%08lX\n", (unsigned long)hr);
        if (err)
            *err = "D3D11 设备创建失败";
        destroy();
        return false;
    }

    pl_d3d11_params params = pl_d3d11_default_params;
    params.device = static_cast<ID3D11Device*>(device_);
    d3d11_ = pl_d3d11_create(log_, &params);
    if (!d3d11_) {
        if (err)
            *err = "libplacebo 无法使用该 D3D11 设备";
        destroy();
        return false;
    }
    gpu_ = d3d11_->gpu;
    return true;
}

bool D3D11Context::createFromDevice(void* d3d11Device, std::string* err)
{
    destroy();

    pl_log_params logParams = pl_log_default_params;
    logParams.log_level = PL_LOG_WARN;
    log_ = pl_log_create(PL_API_VER, &logParams);
    if (!log_) {
        if (err)
            *err = "无法创建 libplacebo 日志上下文";
        return false;
    }

    auto* device = static_cast<ID3D11Device*>(d3d11Device);
    if (!device) {
        if (err)
            *err = "缺少 D3D11 设备";
        destroy();
        return false;
    }

    // 借用外部设备：我们自己持有引用，device_/context_ 仅用于识别，不释放外部对象。
    device->AddRef();
    device_ = device;
    device->GetImmediateContext(reinterpret_cast<ID3D11DeviceContext**>(&context_));

    pl_d3d11_params params = pl_d3d11_default_params;
    params.device = device;
    d3d11_ = pl_d3d11_create(log_, &params);
    if (!d3d11_) {
        if (err)
            *err = "libplacebo 无法使用该 D3D11 设备";
        destroy();
        return false;
    }
    gpu_ = d3d11_->gpu;
    adapterName_ = "qt-rhi-device";
    return true;
}

void D3D11Context::finish()
{
    if (gpu_)
        pl_gpu_finish(gpu_);
}

void D3D11Context::destroy()
{
    if (d3d11_) {
        pl_d3d11_destroy(&d3d11_);
        d3d11_ = nullptr;
        gpu_ = nullptr;
    }
    // device/context 由我们自己创建并持有：pl_d3d11 只持有引用。
    if (device_) {
        static_cast<ID3D11Device*>(device_)->Release();
        device_ = nullptr;
    }
    if (context_) {
        static_cast<ID3D11DeviceContext*>(context_)->Release();
        context_ = nullptr;
    }
    if (log_) {
        pl_log_destroy(&log_);
        log_ = nullptr;
    }
    adapterName_.clear();
}

} // namespace cpap::pipeline
