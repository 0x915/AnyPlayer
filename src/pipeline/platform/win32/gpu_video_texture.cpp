// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/platform/win32/gpu_video_texture.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <d3d11.h>

#include <cstdio>

namespace cpap::pipeline {

GpuVideoTexture::~GpuVideoTexture()
{
    destroy();
}

bool GpuVideoTexture::create(GpuContext& ctx, void* d3d11Device, int width, int height, bool hdr,
                             std::string* err)
{
    destroy();
    ctx_ = &ctx;
    width_ = width;
    height_ = height;
    hdr_ = hdr;

    auto* device = static_cast<ID3D11Device*>(d3d11Device);
    if (!device) {
        *err = "需要有效的 D3D11 设备（与 Qt 场景图同一个）";
        return false;
    }

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = UINT(width);
    desc.Height = UINT(height);
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = hdr ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    // 渲染由 libplacebo（同设备的独立上下文）完成，Qt 只采样；两者都需要绑定。
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags = 0;

    auto* texture = static_cast<ID3D11Texture2D*>(nullptr);
    HRESULT hr = device->CreateTexture2D(&desc, nullptr, &texture);
    if (FAILED(hr) || !texture) {
        std::fprintf(stderr, "[gpuvideo] CreateTexture2D 失败: 0x%08lX\n", (unsigned long)hr);
        *err = "创建 D3D11 纹理失败";
        return false;
    }
    texture_ = texture;

    pl_d3d11_wrap_params wrap = {};
    wrap.tex = texture;
    wrap.fmt = desc.Format;
    wrap.w = width;
    wrap.h = height;
    tex_ = pl_d3d11_wrap(ctx.gpu(), &wrap);
    if (!tex_) {
        *err = "pl_d3d11_wrap 失败";
        destroy();
        return false;
    }
    return true;
}

void GpuVideoTexture::finishWrites()
{
    if (ctx_)
        ctx_->finish();
}

void GpuVideoTexture::destroy()
{
    if (tex_) {
        pl_tex_destroy(ctx_ ? ctx_->gpu() : nullptr, &tex_);
        tex_ = nullptr;
    }
    if (texture_) {
        static_cast<ID3D11Texture2D*>(texture_)->Release();
        texture_ = nullptr;
    }
    ctx_ = nullptr;
}

} // namespace cpap::pipeline
