// SPDX-License-Identifier: LGPL-2.1-or-later
//
// D3D11 GPU 上下文（Windows）：用**我们自己的** ID3D11Device 创建 libplacebo GPU。
//
// 同一个设备随后交给 Qt 场景图（QQuickGraphicsDevice::fromDeviceObjects），
// 因此 libplacebo 渲染出的纹理被 Qt 直接采样——全程 GPU，无回读、无跨 API。
#pragma once

#include <string>

#include <libplacebo/d3d11.h>

#include "cpap/pipeline/gpu_context.h"

namespace cpap::pipeline {

class D3D11Context final : public GpuContext {
public:
    D3D11Context();
    ~D3D11Context() override;

    D3D11Context(const D3D11Context&) = delete;
    D3D11Context& operator=(const D3D11Context&) = delete;

    /// preferIntegrated：优先核显（显示输出通常挂在核显上，避免跨 GPU 拷贝）。
    bool create(bool preferIntegrated, std::string* err);

    /// 直接使用外部 D3D11 设备（Qt 场景图实际使用的那个），保证纹理可被 Qt 采样。
    bool createFromDevice(void* d3d11Device, std::string* err);
    void destroy();

    pl_gpu gpu() const override { return gpu_; }
    pl_log log() const override { return log_; }
    bool valid() const override { return gpu_ != nullptr; }
    void finish() override;

    /// 交给 Qt 的两个原生对象（ID3D11Device* / ID3D11DeviceContext*）。
    void* device() const { return device_; }
    void* deviceContext() const { return context_; }

    const std::string& adapterName() const { return adapterName_; }
    bool isIntegrated() const { return integrated_; }

private:
    pl_log log_ = nullptr;
    pl_d3d11 d3d11_ = nullptr;
    pl_gpu gpu_ = nullptr;
    void* device_ = nullptr;
    void* context_ = nullptr;
    std::string adapterName_;
    bool integrated_ = false;
};

} // namespace cpap::pipeline
