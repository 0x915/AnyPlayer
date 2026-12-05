// SPDX-License-Identifier: LGPL-2.1-or-later
//
// GPU 上下文抽象：渲染算法只依赖 libplacebo 的 pl_gpu，不关心底层是 Vulkan 还是 D3D11。
//
// 为什么需要它：Windows 上 Qt 的 HDR 交换链只在 D3D11 后端实现（Qt 6.8），
// 而「视频全在 GPU、不回读 CPU」要求渲染目标与 Qt 采样使用同一个 API/设备。
// 因此 Windows 走 pl_d3d11，Android/Linux 继续走 pl_vulkan，算法代码完全相同（C2）。
#pragma once

#include <libplacebo/gpu.h>
#include <libplacebo/log.h>

namespace cpap::pipeline {

class GpuContext {
public:
    virtual ~GpuContext() = default;

    virtual pl_gpu gpu() const = 0;
    virtual pl_log log() const = 0;
    virtual bool valid() const = 0;

    /// 等待 GPU 完成（跨线程/跨模块交接前的同步点，不做 CPU 拷贝）。
    virtual void finish() = 0;
};

} // namespace cpap::pipeline
