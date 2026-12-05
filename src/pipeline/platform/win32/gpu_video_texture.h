// SPDX-License-Identifier: LGPL-2.1-or-later
//
// GPU 内的视频纹理（Windows / D3D11）：与 Qt 场景图同一个设备、同一个 API。
//
//   ID3D11Texture2D（本类创建）
//        ├─ pl_d3d11_wrap → libplacebo 直接渲染进去
//        └─ 交给 Qt 的 QRhiTexture 直接采样
//
// 没有任何 GPU→CPU→GPU 的拷贝，也没有跨 API 句柄交换。
#pragma once

#include <string>

#include <libplacebo/d3d11.h>

#include "cpap/pipeline/gpu_context.h"

namespace cpap::pipeline {

class GpuVideoTexture {
public:
    GpuVideoTexture() = default;
    ~GpuVideoTexture();

    GpuVideoTexture(const GpuVideoTexture&) = delete;
    GpuVideoTexture& operator=(const GpuVideoTexture&) = delete;

    /// hdr=true → RGBA16F（scRGB 线性），否则 RGBA8。
    /// d3d11Device 必须是创建 pl_gpu 的那个设备（同一设备才能 wrap）。
    bool create(GpuContext& ctx, void* d3d11Device, int width, int height, bool hdr,
                std::string* err);
    void destroy();

    bool valid() const { return tex_ != nullptr; }
    pl_tex placeboTexture() const { return tex_; }
    void* d3d11Texture() const { return texture_; }
    bool isHdr() const { return hdr_; }
    int width() const { return width_; }
    int height() const { return height_; }

    /// 渲染完成后调用：等待 GPU 完成（仅 GPU 同步）。
    void finishWrites();

private:
    GpuContext* ctx_ = nullptr;
    void* texture_ = nullptr;
    pl_tex tex_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    bool hdr_ = false;
};

} // namespace cpap::pipeline
