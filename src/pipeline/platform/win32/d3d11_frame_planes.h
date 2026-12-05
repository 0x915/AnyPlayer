// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 把 d3d11va 解码出的硬件纹理包成 libplacebo 的平面（零拷贝）。
//
// 硬件帧在 GPU 上；直接以着色器视图采样即可，不需要 av_hwframe_transfer_data。
// 解码器给的纹理是纹理数组，用 array_slice 选片；NV12/P010 的色度平面按半尺寸视图取。
#pragma once

#include <string>
#include <vector>

#include <libplacebo/d3d11.h>

#include "pipeline/vulkan/placebo_renderer.h"

namespace cpap::pipeline {

class D3D11Context;

class D3D11FramePlanes {
public:
    D3D11FramePlanes() = default;
    ~D3D11FramePlanes();

    D3D11FramePlanes(const D3D11FramePlanes&) = delete;
    D3D11FramePlanes& operator=(const D3D11FramePlanes&) = delete;

    /// bitDepth：8（NV12）或 10/12（P010）。
    bool wrap(D3D11Context& ctx, void* texture, int arraySlice, int width, int height,
              int bitDepth, PlaceboRenderer::ExternalPlanes* out);
    void release();

private:
    struct Entry {
        void* texture = nullptr;
        int slice = 0;
        int bitDepth = 0;
        pl_tex y = nullptr;
        pl_tex uv = nullptr;
        unsigned long long lastUsed = 0;
    };

    D3D11Context* ctx_ = nullptr;
    std::vector<Entry> cache_;
    unsigned long long tick_ = 0;
};

} // namespace cpap::pipeline

