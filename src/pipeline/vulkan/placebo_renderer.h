// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 视频渲染器唯一实现：libplacebo on Vulkan。
//
// 三平台共用同一份算法与参数映射；平台差异只在解码器选哪个 hwaccel 与
// IFrameBridge 垫片，不在这一层。
#pragma once

#include <string>
#include <vector>

#include <libplacebo/gpu.h>
#include <libplacebo/renderer.h>

#include "cpap/pipeline/gpu_context.h"
#include "cpap/pipeline/video_renderer.h"

namespace cpap::pipeline {


class PlaceboRenderer final : public IVideoRenderer {
public:
    PlaceboRenderer();
    ~PlaceboRenderer() override;

    PlaceboRenderer(const PlaceboRenderer&) = delete;
    PlaceboRenderer& operator=(const PlaceboRenderer&) = delete;

    bool init(const RenderSettings& settings, const OutputSpec& out,
              void* vkContext, std::string* err) override;
    void updateSettings(const RenderSettings& settings) override;
    void updateOutput(const OutputSpec& out) override;

    bool render(const DecodedFrame& frame, void* imported,
                const std::vector<OverlayLayer>& overlays,
                const RenderTarget& target, std::string* err) override;
    void clear(const RenderTarget& target) override;
    OutputColorSpace outputColorSpace() const override { return actualSpace_; }

    /// 外部呈现纹理要换掉时调用：丢掉渲染器缓存里对旧纹理的引用。
    void flushCache();
    bool readbackRgba8(std::vector<uint8_t>* rgba, int* width, int* height, std::string* err);


    /// 回读像素格式（决定上层如何构造图像）。
    enum class PixelFormat { Rgba8, Rgba16F };

    /// 回读一帧原始像素：SDR 输出 → Rgba8，HDR(scRGB) 输出 → Rgba16F（线性）。
    /// 管线层不依赖 Qt Gui，因此这里只给字节与格式。
    bool readbackFrame(std::vector<uint8_t>* data, int* width, int* height,
                       PixelFormat* format, std::string* err);

    /// 外部纹理平面（硬件帧直通）：调用方把平台纹理包成 pl_tex 后传入。
    struct ExternalPlanes {
        pl_tex textures[4] = {};
        int count = 0;
        int components[4] = {1, 2, 0, 0};
    };

    const std::string& lastError() const { return err_; }
    int targetWidth() const { return targetW_; }
    int targetHeight() const { return targetH_; }

private:
    bool ensureTarget(int width, int height, OutputColorSpace space, std::string* err);
    bool uploadSource(const DecodedFrame& frame, pl_frame* src, std::string* err);
    bool uploadOverlays(const std::vector<OverlayLayer>& overlays, std::string* err);
    /// 最后一趟：把叠加层混到已经渲染好的目标纹理上（不经过任何视频滤镜）。
    bool blendOverlays(pl_frame& dst, std::string* err);
    pl_render_params buildParams();
    void releasePlanes();
    /// 锐化用户着色器（mpv 语法）：强度变化时重建，0 时释放。
    void updateSharpenHook();

    GpuContext* vk_ = nullptr;
    pl_renderer renderer_ = nullptr;
    pl_renderer overlayRenderer_ = nullptr;   ///< 只做字幕合成，避免和主渲染器抢缓存
    RenderSettings settings_;
    OutputSpec output_;
    OutputColorSpace actualSpace_ = OutputColorSpace::SdrRec709;

    pl_tex target_ = nullptr;
    int targetW_ = 0;
    int targetH_ = 0;
    pl_fmt targetFmt_ = nullptr;

    pl_tex planeTex_[4] = {};
    pl_tex overlayTex_[8] = {};
    uint64_t overlayRevision_[8] = {};   ///< 已上传的位图版本号（0 = 需要重传）

    // pl_overlay 只保存指针，生命周期必须覆盖 pl_render_image 调用。
    mutable std::vector<pl_overlay> overlays_;
    mutable std::vector<pl_overlay_part> overlayParts_;

    // libplacebo 的参数结构体需要稳定地址（渲染时只读取指针），因此常驻成员。
    mutable pl_deband_params debandParams_{};
    mutable pl_dither_params ditherParams_{};
    mutable pl_color_adjustment adjustParams_{};
    mutable pl_color_map_params colorMapParams_{};

    // 锐化：pl_hook 由 pl_mpv_user_shader_parse 创建，需手工销毁。
    const pl_hook* sharpenHook_ = nullptr;
    double sharpenHookStrength_ = -1.0;
    const pl_hook* hooks_[1] = {nullptr};

    std::string err_;
};

} // namespace cpap::pipeline



