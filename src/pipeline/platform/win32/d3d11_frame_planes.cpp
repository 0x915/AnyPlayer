// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/platform/win32/d3d11_frame_planes.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdio>

#include "pipeline/platform/win32/d3d11_context.h"

// FFmpeg 的 AVPixelFormat 数值（避免在平台层引入 FFmpeg 头）。
namespace {
constexpr int kAvPixNv12 = 23;
constexpr int kAvPixP010 = 123;
} // namespace

namespace cpap::pipeline {

D3D11FramePlanes::~D3D11FramePlanes()
{
    release();
}

void D3D11FramePlanes::release()
{
    if (ctx_) {
        for (auto& e : cache_) {
            if (e.y)
                pl_tex_destroy(ctx_->gpu(), &e.y);
            if (e.uv)
                pl_tex_destroy(ctx_->gpu(), &e.uv);
        }
    }
    cache_.clear();
    ctx_ = nullptr;
}

bool D3D11FramePlanes::wrap(D3D11Context& ctx, void* texture, int arraySlice, int width,
                            int height, int bitDepth, PlaceboRenderer::ExternalPlanes* out)
{
    if (!texture || width <= 0 || height <= 0 || !out)
        return false;
    if (ctx_ && ctx_ != &ctx)
        release();
    ctx_ = &ctx;

    tick_++;
    for (auto& e : cache_) {
        if (e.texture == texture && e.slice == arraySlice) {
            e.lastUsed = tick_;
            out->count = 2;
            out->textures[0] = e.y;
            out->textures[1] = e.uv;
            out->components[0] = 1;
            out->components[1] = 2;
            return true;
        }
    }

    const bool tenBit = bitDepth > 8;
    const DXGI_FORMAT fmtY = tenBit ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM;
    const DXGI_FORMAT fmtUV = tenBit ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R8G8_UNORM;

    pl_d3d11_wrap_params py = {};
    py.tex = static_cast<ID3D11Resource*>(texture);
    py.array_slice = arraySlice;
    py.fmt = fmtY;
    py.w = width;
    py.h = height;
    pl_tex ty = pl_d3d11_wrap(ctx.gpu(), &py);

    pl_d3d11_wrap_params puv = {};
    puv.tex = static_cast<ID3D11Resource*>(texture);
    puv.array_slice = arraySlice;
    puv.fmt = fmtUV;
    puv.w = width / 2;
    puv.h = height / 2;
    pl_tex tuv = pl_d3d11_wrap(ctx.gpu(), &puv);

    if (!ty || !tuv) {
        if (ty)
            pl_tex_destroy(ctx.gpu(), &ty);
        if (tuv)
            pl_tex_destroy(ctx.gpu(), &tuv);
        std::fprintf(stderr, "[cpap] 无法包装硬件帧纹理（bitDepth %d）\n", bitDepth);
        return false;
    }

    // 缓存控制在 12 个（硬件解码池通常 8~16 张）。
    if (cache_.size() >= 12) {
        auto oldest = cache_.begin();
        for (auto it = cache_.begin(); it != cache_.end(); ++it) {
            if (it->lastUsed < oldest->lastUsed)
                oldest = it;
        }
        if (oldest->y)
            pl_tex_destroy(ctx.gpu(), &oldest->y);
        if (oldest->uv)
            pl_tex_destroy(ctx.gpu(), &oldest->uv);
        cache_.erase(oldest);
    }

    Entry entry;
    entry.texture = texture;
    entry.slice = arraySlice;
    entry.bitDepth = bitDepth;
    entry.y = ty;
    entry.uv = tuv;
    entry.lastUsed = tick_;
    cache_.push_back(entry);

    out->count = 2;
    out->textures[0] = ty;
    out->textures[1] = tuv;
    out->components[0] = 1;
    out->components[1] = 2;
    return true;
}

} // namespace cpap::pipeline

