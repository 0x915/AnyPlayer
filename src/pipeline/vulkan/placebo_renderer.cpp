// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/vulkan/placebo_renderer.h"

#include <algorithm>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <cstring>

#include <QDebug>

#include <libplacebo/dither.h>
#include <libplacebo/filters.h>
#include <libplacebo/options.h>
#include <libplacebo/shaders/colorspace.h>
#include <libplacebo/shaders/custom.h>
#include <libplacebo/shaders/dithering.h>
#include <libplacebo/shaders/sampling.h>
#include <libplacebo/tone_mapping.h>
#include <libplacebo/utils/upload.h>
#include <libplacebo/vulkan.h>
#include "cpap/pipeline/gpu_context.h"

namespace cpap::pipeline {

namespace {

// AVColorPrimaries / AVColorTransferCharacteristic / AVColorSpace 的整数值
// （契约层用 int 转递，避免 vulkan/ 目录依赖 FFmpeg 头文件）。
enum AvPrimaries {
    AvPriBt709 = 1,
    AvPriBt470M = 4,
    AvPriBt470Bg = 5,
    AvPriSmpte170M = 6,
    AvPriSmpte240M = 7,
    AvPriFilm = 8,
    AvPriBt2020 = 9,
    AvPriSmpte428 = 10,
    AvPriSmpte431 = 11,
    AvPriSmpte432 = 12,
    AvPriJedecP22 = 22,
};

enum AvTransfer {
    AvTrcBt709 = 1,
    AvTrcGamma22 = 4,
    AvTrcGamma28 = 5,
    AvTrcSmpte170M = 6,
    AvTrcSmpte240M = 7,
    AvTrcLinear = 8,
    AvTrcIec61966_2_1 = 13,
    AvTrcBt2020_10 = 14,
    AvTrcBt2020_12 = 15,
    AvTrcSmpte2084 = 16,
    AvTrcAribStdB67 = 18,
};

enum AvMatrix {
    AvSpcRgb = 0,
    AvSpcBt709 = 1,
    AvSpcFcc = 4,
    AvSpcBt470Bg = 5,
    AvSpcSmpte170M = 6,
    AvSpcSmpte240M = 7,
    AvSpcYcgco = 8,
    AvSpcBt2020Ncl = 9,
    AvSpcBt2020Cl = 10,
};

pl_color_primaries mapPrimaries(int primaries)
{
    switch (primaries) {
    case AvPriBt709: return PL_COLOR_PRIM_BT_709;
    case AvPriBt470M: return PL_COLOR_PRIM_BT_470M;
    case AvPriBt470Bg: return PL_COLOR_PRIM_BT_601_625;
    case AvPriSmpte170M: return PL_COLOR_PRIM_BT_601_525;
    case AvPriSmpte240M: return PL_COLOR_PRIM_BT_601_525;
    case AvPriFilm: return PL_COLOR_PRIM_FILM_C;
    case AvPriBt2020: return PL_COLOR_PRIM_BT_2020;
    case AvPriSmpte431: return PL_COLOR_PRIM_DCI_P3;
    case AvPriSmpte432: return PL_COLOR_PRIM_DISPLAY_P3;
    case AvPriJedecP22: return PL_COLOR_PRIM_EBU_3213;
    default: return PL_COLOR_PRIM_UNKNOWN;
    }
}

pl_color_transfer mapTransfer(int transfer)
{
    switch (transfer) {
    case AvTrcBt709:
    case AvTrcSmpte170M:
    case AvTrcSmpte240M:
    case AvTrcBt2020_10:
    case AvTrcBt2020_12:
        return PL_COLOR_TRC_BT_1886;
    case AvTrcGamma22: return PL_COLOR_TRC_GAMMA22;
    case AvTrcGamma28: return PL_COLOR_TRC_GAMMA28;
    case AvTrcLinear: return PL_COLOR_TRC_LINEAR;
    case AvTrcIec61966_2_1: return PL_COLOR_TRC_SRGB;
    case AvTrcSmpte2084: return PL_COLOR_TRC_PQ;
    case AvTrcAribStdB67: return PL_COLOR_TRC_HLG;
    default: return PL_COLOR_TRC_UNKNOWN;
    }
}

pl_color_system mapSystem(int matrix, int primaries, bool rgbPlanes)
{
    if (rgbPlanes)
        return PL_COLOR_SYSTEM_RGB;

    switch (matrix) {
    case AvSpcRgb: return PL_COLOR_SYSTEM_RGB;
    case AvSpcBt709: return PL_COLOR_SYSTEM_BT_709;
    case AvSpcFcc:
    case AvSpcBt470Bg:
    case AvSpcSmpte170M: return PL_COLOR_SYSTEM_BT_601;
    case AvSpcSmpte240M: return PL_COLOR_SYSTEM_SMPTE_240M;
    case AvSpcYcgco: return PL_COLOR_SYSTEM_YCGCO;
    case AvSpcBt2020Ncl: return PL_COLOR_SYSTEM_BT_2020_NC;
    case AvSpcBt2020Cl: return PL_COLOR_SYSTEM_BT_2020_C;
    default: break;
    }

    // 未标注：按分辨率猜测（HD → BT.709，SD → BT.601）。
    return primaries == AvPriBt2020 ? PL_COLOR_SYSTEM_BT_2020_NC : PL_COLOR_SYSTEM_BT_709;
}

pl_color_space targetSpace(OutputColorSpace space)
{
    pl_color_space out = {};
    switch (space) {
    case OutputColorSpace::Hdr10Pq:
        out.primaries = PL_COLOR_PRIM_BT_2020;
        out.transfer = PL_COLOR_TRC_PQ;
        break;
    case OutputColorSpace::ScRgbLinear:
        out.primaries = PL_COLOR_PRIM_BT_709;
        out.transfer = PL_COLOR_TRC_SCRGB;
        break;
    case OutputColorSpace::DisplayP3Linear:
        out.primaries = PL_COLOR_PRIM_DISPLAY_P3;
        out.transfer = PL_COLOR_TRC_LINEAR;
        break;
    case OutputColorSpace::SdrRec709:
    case OutputColorSpace::Unknown:
    default:
        out.primaries = PL_COLOR_PRIM_BT_709;
        out.transfer = PL_COLOR_TRC_SRGB;
        break;
    }
    return out;
}

const pl_filter_config* pickFilter(const std::string& name, pl_filter_usage usage,
                                   const pl_filter_config* fallback)
{
    if (name.empty())
        return fallback;
    const pl_filter_config* cfg = pl_find_filter_config(name.c_str(), usage);
    return cfg ? cfg : fallback;
}

/// 目标帧必须显式声明每个平面的分量数，否则 libplacebo 会断言失败
/// （target->planes[i].components > 0）。
void fillTargetFrame(pl_frame* dst, pl_tex tex, OutputColorSpace space, double peakNits)
{
    *dst = pl_frame{};
    dst->num_planes = 1;

    pl_plane& plane = dst->planes[0];
    plane.texture = tex;
    plane.components = tex->params.format->num_components;
    for (int i = 0; i < plane.components && i < 4; i++)
        plane.component_mapping[i] = i;

    dst->repr = pl_color_repr_rgb;
    dst->repr.levels = PL_COLOR_LEVELS_FULL;
    dst->repr.alpha = PL_ALPHA_NONE;
    dst->repr.bits = tex->params.format->type == PL_FMT_FLOAT
                         ? pl_bit_encoding{16, 16, 0}
                         : pl_bit_encoding{8, 8, 0};
    dst->color = targetSpace(space);

    // HDR 目标必须告诉 libplacebo 显示器的峰值亮度：留 0 会被当成 SDR 目标，
    // 整幅 HDR 画面被压到 SDR 白点以内（表现为发灰、发暗、饱和度低）。
    if (space != OutputColorSpace::SdrRec709) {
        dst->color.hdr.min_luma = PL_COLOR_HDR_BLACK;
        dst->color.hdr.max_luma = peakNits > 1.0 ? float(peakNits) : 1000.0f;
    }

    dst->crop = pl_rect2df{0, 0, float(tex->params.w), float(tex->params.h)};
}

} // namespace

PlaceboRenderer::PlaceboRenderer() = default;

PlaceboRenderer::~PlaceboRenderer()
{
    releasePlanes();
    if (sharpenHook_) {
        pl_mpv_user_shader_destroy(&sharpenHook_);
        sharpenHook_ = nullptr;
    }
    if (target_) {
        pl_tex_destroy(vk_ ? vk_->gpu() : nullptr, &target_);
        target_ = nullptr;
    }
    if (renderer_) {
        pl_renderer_destroy(&renderer_);
        renderer_ = nullptr;
    }
    if (overlayRenderer_) {
        pl_renderer_destroy(&overlayRenderer_);
        overlayRenderer_ = nullptr;
    }
}

bool PlaceboRenderer::init(const RenderSettings& settings, const OutputSpec& out,
                             void* vkContext, std::string* err)
{
    err_.clear();
    vk_ = static_cast<GpuContext*>(vkContext);
    if (!vk_ || !vk_->valid()) {
        err_ = "GPU 上下文无效";
        if (err)
            *err = err_;
        return false;
    }

    settings_ = settings;
    output_ = out;
    actualSpace_ = out.colorSpace == OutputColorSpace::Unknown ? OutputColorSpace::SdrRec709
                                                               : out.colorSpace;

    renderer_ = pl_renderer_create(vk_->log(), vk_->gpu());
    if (!renderer_) {        err_ = "无法创建 pl_renderer";
        if (err)
            *err = err_;
        return false;
    }
    return true;
}

void PlaceboRenderer::updateSettings(const RenderSettings& settings)
{
    settings_ = settings;
}

void PlaceboRenderer::updateOutput(const OutputSpec& out)
{
    output_ = out;
    if (out.colorSpace != OutputColorSpace::Unknown)
        actualSpace_ = out.colorSpace;
}

bool PlaceboRenderer::ensureTarget(int width, int height, OutputColorSpace space,
                                     std::string* err)
{
    if (!vk_)
        return false;
    pl_gpu gpu = vk_->gpu();

    if (target_ && targetW_ == width && targetH_ == height && actualSpace_ == space)
        return true;

    if (target_) {
        pl_tex_destroy(gpu, &target_);
        target_ = nullptr;
    }

    // SDR 输出用 RGBA8 足够；HDR 需要 16 位浮点承载 PQ/scRGB 范围。
    const pl_fmt_type wantType = space == OutputColorSpace::SdrRec709
                                     ? PL_FMT_UNORM
                                     : PL_FMT_FLOAT;
    const int wantBytes = space == OutputColorSpace::SdrRec709 ? 1 : 2;

    targetFmt_ = pl_find_fmt(gpu, wantType, 4, wantBytes == 1 ? 8 : 16, 0,
                             pl_fmt_caps(PL_FMT_CAP_RENDERABLE | PL_FMT_CAP_SAMPLEABLE
                                         | PL_FMT_CAP_HOST_READABLE));
    if (!targetFmt_)
        targetFmt_ = pl_find_fmt(gpu, PL_FMT_UNORM, 4, 8, 0,
                                 pl_fmt_caps(PL_FMT_CAP_RENDERABLE | PL_FMT_CAP_SAMPLEABLE
                                             | PL_FMT_CAP_HOST_READABLE));
    if (!targetFmt_) {
        err_ = "没有可用的渲染目标格式（需要 renderable + host-readable）";
        if (err)
            *err = err_;
        return false;
    }

    pl_tex_params tp = {};
    tp.w = width;
    tp.h = height;
    tp.format = targetFmt_;
    tp.sampleable = true;
    tp.renderable = true;
    tp.host_readable = true;
    target_ = pl_tex_create(gpu, &tp);
    if (!target_) {
        err_ = "创建渲染目标纹理失败";
        if (err)
            *err = err_;
        return false;
    }

    targetW_ = width;
    targetH_ = height;
    actualSpace_ = space;
    return true;
}

bool PlaceboRenderer::uploadSource(const DecodedFrame& frame, pl_frame* src, std::string* err)
{
    pl_gpu gpu = vk_->gpu();
    *src = pl_frame{};
    src->num_planes = frame.numPlanes;
    if (frame.numPlanes <= 0 || frame.numPlanes > 4) {
        *err = "帧没有可用的平面数据";
        return false;
    }

    bool rgb = true;
    for (int p = 0; p < frame.numPlanes; p++) {
        const PlaneInfo& pi = frame.planes[p];
        // 只填该平面真实存在的分量；其余必须为 0，否则会被当成 4 分量打包格式。
        int sizes[4] = {0, 0, 0, 0};
        int shifts[4] = {0, 0, 0, 0};
        for (int c = 0; c < pi.components && c < 4; c++) {
            sizes[c] = pi.bits[c];
            shifts[c] = pi.shifts[c];
        }

        pl_plane_data data = {};
        data.type = PL_FMT_UNORM;
        data.width = pi.width;
        data.height = pi.height;
        data.pixel_stride = pi.pixelStride > 0 ? pi.pixelStride : 1;
        data.row_stride = pi.rowStride;
        data.pixels = pi.data;
        pl_plane_data_from_comps(&data, sizes, shifts);
        // 规范分量序号：RGB(A) 从 0 开始；YCbCr 的第 p 个平面从 p 开始
        //（NV12 的色度平面是 {1,2}，不是 {0,1}，否则色度会被当成亮度）。
        const int base = pi.components >= 3 ? 0 : p;
        for (int c = 0; c < pi.components && c < 4; c++)
            data.component_map[c] = base + c;

        // 只有一个平面承载 3 个分量 → RGB；其余按 YCbCr 解释。
        if (p == 0 && pi.components < 3)
            rgb = false;

        pl_plane plane = {};
        if (!pl_upload_plane(gpu, &plane, &planeTex_[p], &data)) {
            *err = "上传第 " + std::to_string(p) + " 个平面失败";
            return false;
        }
        plane.shift_x = 0.0f;  // 大多数内容为 MPEG-2 左对齐色度（S2 解析 AVChromaLocation）
        plane.shift_y = 0.0f;
        src->planes[p] = plane;
    }
    for (int p = frame.numPlanes; p < 4; p++) {
        if (planeTex_[p]) {
            pl_tex_destroy(gpu, &planeTex_[p]);
            planeTex_[p] = nullptr;
        }
    }

    const ColorInfo& ci = frame.color;
    src->repr = pl_color_repr_unknown;
    src->repr.sys = mapSystem(ci.matrix, ci.primaries, rgb);
    src->repr.levels = ci.fullRange ? PL_COLOR_LEVELS_FULL : PL_COLOR_LEVELS_LIMITED;
    src->repr.alpha = PL_ALPHA_UNKNOWN;
    src->repr.bits.sample_depth = frame.planes[0].bits[0] > 0 ? frame.planes[0].bits[0] : 8;
    src->repr.bits.color_depth = frame.bitDepth > 0 ? frame.bitDepth : 8;
    src->repr.bits.bit_shift = frame.bitShift;

    src->color.primaries = mapPrimaries(ci.primaries);
    src->color.transfer = mapTransfer(ci.transfer);
    src->color.hdr.max_cll = float(ci.maxContentLightLevel);
    src->color.hdr.max_fall = float(ci.maxFrameAverageLightLevel);
    if (ci.maxLuminance > 0)
        src->color.hdr.max_luma = float(ci.maxLuminance);
    if (ci.minLuminance > 0)
        src->color.hdr.min_luma = float(ci.minLuminance);
    if (std::isnan(src->color.hdr.max_luma) || src->color.hdr.max_luma < 0)
        src->color.hdr.max_luma = 0;

    src->crop = pl_rect2df{0, 0, float(frame.width), float(frame.height)};
    return true;
}

bool PlaceboRenderer::uploadOverlays(const std::vector<OverlayLayer>& overlays,
                                       std::string* err)
{
    pl_gpu gpu = vk_->gpu();
    overlays_.clear();
    overlayParts_.clear();

    for (size_t i = 0; i < overlays.size(); i++) {
        const OverlayLayer& layer = overlays[i];
        const int texW = layer.sourceWidth();
        const int texH = layer.sourceHeight();
        if (layer.kind != OverlayLayer::Kind::Bitmap || !layer.pixels || layer.width <= 0
            || layer.height <= 0 || texW <= 0 || texH <= 0)
            continue;

        if (i >= 8) {
            *err = "叠加层数量超过上限（8）";
            return false;
        }

        if (!overlayTex_[i] || overlayTex_[i]->params.w != texW
            || overlayTex_[i]->params.h != texH) {
            if (overlayTex_[i])
                pl_tex_destroy(gpu, &overlayTex_[i]);
            pl_fmt fmt = pl_find_fmt(gpu, PL_FMT_UNORM, 4, 8, 8,
                                     pl_fmt_caps(PL_FMT_CAP_SAMPLEABLE));
            if (!fmt) {
                *err = "没有可用的叠加层纹理格式";
                return false;
            }
            pl_tex_params tp = {};
            tp.w = texW;
            tp.h = texH;
            tp.format = fmt;
            tp.sampleable = true;
            tp.host_writable = true;
            overlayTex_[i] = pl_tex_create(gpu, &tp);
            overlayRevision_[i] = 0;   // 尺寸变了必须重传
        }
        if (!overlayTex_[i]) {
            *err = "创建叠加层纹理失败";
            return false;
        }

        // 内容没变就不重传：字幕位图通常每秒只变几次，而超采样后位图有 4 倍像素。
        const bool needUpload = overlayRevision_[i] != layer.revision || layer.revision == 0;
        if (needUpload) {
            pl_tex_transfer_params xfer = {};
            xfer.tex = overlayTex_[i];
            xfer.row_pitch = size_t(layer.stride > 0 ? layer.stride : texW * 4);
            xfer.ptr = const_cast<uint8_t*>(layer.pixels);
            if (!pl_tex_upload(gpu, &xfer)) {
                *err = "上传叠加层数据失败";
                return false;
            }
            overlayRevision_[i] = layer.revision;
        }

        pl_overlay_part part = {};
        // src 是位图像素（可能大于显示尺寸 → 由 GPU 采样缩小），dst 是显示矩形。
        part.src = pl_rect2df{0, 0, float(texW), float(texH)};
        part.dst = pl_rect2df{float(layer.x), float(layer.y),
                              float(layer.x + layer.width), float(layer.y + layer.height)};
        overlayParts_.push_back(part);

        pl_overlay ov = {};
        ov.tex = overlayTex_[i];
        ov.mode = PL_OVERLAY_NORMAL;
        ov.coords = PL_OVERLAY_COORDS_DST_CROP;
        ov.repr = pl_color_repr_rgb;
        ov.repr.alpha = PL_ALPHA_INDEPENDENT;
        // 位深必须显式给出：libass 的位图是 8 位 UNORM，缺省 0 会让
        // libplacebo 用 (1<<depth)-1 归一化时除零，颜色会算成垃圾（实测绿色变蓝色）。
        ov.repr.bits = pl_bit_encoding{8, 8, 0};
        ov.color = pl_color_space_srgb;
        ov.num_parts = 1;
        overlays_.push_back(ov);
    }

    // 上面的 push_back 可能让 parts 重新分配，这里统一回填指针。
    for (size_t i = 0; i < overlays_.size(); i++)
        overlays_[i].parts = &overlayParts_[i];

    return true;
}

pl_render_params PlaceboRenderer::buildParams()
{
    pl_render_params params = pl_render_default_params;

    updateSharpenHook();
    if (sharpenHook_) {
        hooks_[0] = sharpenHook_;
        params.hooks = hooks_;
        params.num_hooks = 1;
    }


    params.upscaler = pickFilter(settings_.scale.upscaler, PL_FILTER_UPSCALING,
                                 &pl_filter_ewa_lanczossharp);
    params.downscaler = pickFilter(settings_.scale.downscaler, PL_FILTER_DOWNSCALING,
                                   &pl_filter_hermite);
    params.plane_upscaler = pickFilter(settings_.scale.chroma, PL_FILTER_UPSCALING,
                                       &pl_filter_bilinear);
    params.plane_downscaler = pickFilter(settings_.scale.chroma, PL_FILTER_DOWNSCALING,
                                         &pl_filter_bilinear);
    params.antiringing_strength = float(settings_.scale.antiring);

    params.sigmoid_params = settings_.scale.sigmoidUpscaling ? &pl_sigmoid_default_params
                                                             : nullptr;

    if (settings_.scale.correctDownscaling)
        params.skip_anti_aliasing = false;
    if (settings_.scale.linearDownscaling)
        params.disable_linear_scaling = false;

    debandParams_ = pl_deband_default_params;
    debandParams_.iterations = settings_.deband.enabled ? settings_.deband.iterations : 0;
    debandParams_.threshold = float(settings_.deband.threshold);
    debandParams_.grain = float(settings_.deband.grain);
    params.deband_params = settings_.deband.enabled ? &debandParams_ : nullptr;

    ditherParams_ = pl_dither_default_params;
    if (settings_.detail.dither == "none") {
        params.dither_params = nullptr;
    } else {
        ditherParams_.method = settings_.detail.dither == "ordered" ? PL_DITHER_ORDERED_FIXED
                                                                    : PL_DITHER_BLUE_NOISE;
        params.dither_params = &ditherParams_;
    }

    adjustParams_ = pl_color_adjustment_neutral;
    // UI 语义：整形参数 0 为中性，libplacebo 以 1.0 为中性。
    adjustParams_.gamma = 1.0f + float(settings_.adjust.gamma);
    adjustParams_.contrast = 1.0f + float(settings_.adjust.contrast);
    adjustParams_.brightness = float(settings_.adjust.brightness);
    adjustParams_.saturation = 1.0f + float(settings_.adjust.saturation);
    adjustParams_.hue = float(settings_.adjust.hue);
    params.color_adjustment = &adjustParams_;

    colorMapParams_ = pl_color_map_default_params;
    if (settings_.toneMapping != "clip") {
        const pl_tone_map_function* fn = pl_find_tone_map_function(settings_.toneMapping.c_str());
        if (fn)
            colorMapParams_.tone_mapping_function = fn;
    }
    params.color_map_params = &colorMapParams_;

    // 动态峰值检测必须开着：源往往没有 HDR10 静态元数据（src max_luma=0），
    // 不检测就只能假设源峰值 = SDR 白点，整幅 HDR 会被压暗（实测 553nits → 209nits）。
    // 代价是它会按场景峰值自动归一化，亮度/对比度滑块的响应因此是跳变的
    // （实测 0.02 无变化、0.05 直接顶到显示器峰值），这是自动峰值跟踪的固有行为。
    params.peak_detect_params = &pl_peak_detect_default_params;
    params.background = PL_CLEAR_COLOR;
    params.border = PL_CLEAR_COLOR;
    params.background_color[0] = 0.0f;
    params.background_color[1] = 0.0f;
    params.background_color[2] = 0.0f;
    params.background_transparency = 0.0f;

    return params;
}

bool PlaceboRenderer::render(const DecodedFrame& frame, void* imported,
                               const std::vector<OverlayLayer>& overlays,
                               const RenderTarget& target, std::string* err)
{
    err_.clear();
    if (!vk_ || !renderer_) {
        err_ = "渲染器未初始化";
        if (err)
            *err = err_;
        return false;
    }

    pl_frame src = {};
    if (imported) {
        // 硬件帧直通：调用方已把平台纹理包成 pl_tex（见 ExternalPlanes）。
        const auto* planes = static_cast<const ExternalPlanes*>(imported);
        if (!planes || planes->count <= 0)
            return false;
        src.num_planes = planes->count;
        const bool rgb = planes->count == 1 && planes->components[0] >= 3;
        for (int p = 0; p < planes->count && p < 4; p++) {
            src.planes[p].texture = planes->textures[p];
            src.planes[p].components = planes->components[p];
            const int base = planes->components[p] >= 3 ? 0 : p;
            for (int c = 0; c < planes->components[p] && c < 4; c++)
                src.planes[p].component_mapping[c] = base + c;
            src.planes[p].shift_x = 0.0f;
            src.planes[p].shift_y = 0.0f;
        }
        const ColorInfo& ci = frame.color;
        src.repr = pl_color_repr_unknown;
        src.repr.sys = mapSystem(ci.matrix, ci.primaries, rgb);
        src.repr.levels = ci.fullRange ? PL_COLOR_LEVELS_FULL : PL_COLOR_LEVELS_LIMITED;
        src.repr.alpha = PL_ALPHA_UNKNOWN;
        src.repr.bits.sample_depth = frame.bitDepth > 0 ? frame.bitDepth : 8;
        src.repr.bits.color_depth = frame.bitDepth > 0 ? frame.bitDepth : 8;
        src.repr.bits.bit_shift = frame.bitShift;
        src.color = pl_color_space_unknown;
        src.color.primaries = mapPrimaries(ci.primaries);
        src.color.transfer = mapTransfer(ci.transfer);
        src.color.hdr.max_cll = float(ci.maxContentLightLevel);
        src.color.hdr.max_fall = float(ci.maxFrameAverageLightLevel);
        if (ci.maxLuminance > 0)
            src.color.hdr.max_luma = float(ci.maxLuminance);
        if (ci.minLuminance > 0)
            src.color.hdr.min_luma = float(ci.minLuminance);
        src.crop = pl_rect2df{0, 0, float(frame.native.width), float(frame.native.height)};
    } else {
        if (!uploadSource(frame, &src, err))
            return false;
    }

    int width = target.width > 0 ? target.width : frame.width;
    int height = target.height > 0 ? target.height : frame.height;
    if (width <= 0 || height <= 0) {
        err_ = "渲染目标尺寸无效";
        if (err)
            *err = err_;
        return false;
    }

    const OutputColorSpace space = target.colorSpace == OutputColorSpace::Unknown
                                       ? actualSpace_
                                       : target.colorSpace;
    if (!ensureTarget(width, height, space, err))
        return false;

    pl_tex ownTex = target_;
    pl_tex nativeTex = nullptr;
    if (target.native) {
        auto* native = static_cast<pl_tex*>(target.native);
        if (native && *native)
            nativeTex = *native;
    }
    if (!ownTex) {
        err_ = "没有可用的渲染目标纹理";
        if (err)
            *err = err_;
        return false;
    }

    if (!uploadOverlays(overlays, err))
        return false;

    pl_frame dst = {};
    fillTargetFrame(&dst, nativeTex ? nativeTex : ownTex, space, target.peakNits);

    static bool loggedColor = false;
    if (!loggedColor) {
        loggedColor = true;
        qInfo("[cpap] 渲染色彩：src trc=%d prim=%d max_luma=%.1f → dst trc=%d max_luma=%.1f"
              " (来自 target.peakNits=%.1f)",
              int(src.color.transfer), int(src.color.primaries), src.color.hdr.max_luma,
              int(dst.color.transfer), dst.color.hdr.max_luma, target.peakNits);
    }

    // ① 视频：VK 滤镜（缩放/色度/去色带/抖动/色调映射/锐化/抖动）只作用在这一步。
    //    叠加层不挂在源帧上——否则 libplacebo 会把它们合成进「滤镜后的中间帧」，
    //    视频调色/缩放参数就有机会影响字幕。
    pl_render_params params = buildParams();
    src.overlays = nullptr;
    src.num_overlays = 0;
    if (!pl_render_image(renderer_, &src, &dst, &params)) {
        err_ = "pl_render_image 失败";
        if (err)
            *err = err_;
        return false;
    }

    // ② 字幕：绝对的最后一步。image=NULL 走 libplacebo 的「只画叠加层」路径，
    //    直接混到已经渲染好的目标纹理上，视频滤镜不再参与。
    if (!overlays_.empty()) {
        if (!blendOverlays(dst, err))
            return false;
    }
    return true;
}

bool PlaceboRenderer::blendOverlays(pl_frame& dst, std::string* err)
{
    if (!vk_)
        return false;
    // 叠加层单独一个渲染器实例：和主渲染器混用会让 libplacebo 的缓存来回失效。
    if (!overlayRenderer_) {
        overlayRenderer_ = pl_renderer_create(vk_->log(), vk_->gpu());
        if (!overlayRenderer_) {
            err_ = "创建叠加层渲染器失败";
            return false;
        }
    }

    dst.overlays = overlays_.data();
    dst.num_overlays = int(overlays_.size());

    pl_render_params params = pl_render_default_params;
    // 目标里已经有视频了：绝不能清除，只做混合。
    params.background = PL_CLEAR_SKIP;
    params.border = PL_CLEAR_SKIP;
    params.skip_target_clearing = true;
    params.deband_params = nullptr;
    params.dither_params = nullptr;
    params.peak_detect_params = nullptr;
    params.color_adjustment = nullptr;
    params.sigmoid_params = nullptr;
    params.upscaler = &pl_filter_bilinear;
    params.downscaler = &pl_filter_bilinear;
    params.plane_upscaler = &pl_filter_bilinear;
    params.plane_downscaler = &pl_filter_bilinear;

    if (!pl_render_image(overlayRenderer_, nullptr, &dst, &params)) {
        err_ = "叠加层合成失败";
        return false;
    }
    return true;
}

void PlaceboRenderer::clear(const RenderTarget& target)
{
    if (!vk_ || !renderer_)
        return;
    int width = target.width > 0 ? target.width : targetW_;
    int height = target.height > 0 ? target.height : targetH_;
    if (width <= 0 || height <= 0)
        return;
    if (!ensureTarget(width, height, actualSpace_, &err_))
        return;

    pl_frame dst = {};
    fillTargetFrame(&dst, target_, actualSpace_, target.peakNits);
    const float black[3] = {0.0f, 0.0f, 0.0f};
    pl_frame_clear(vk_->gpu(), &dst, black);
}

void PlaceboRenderer::updateSharpenHook()
{
    const double strength = std::clamp(settings_.detail.sharpen, 0.0, 3.0);
    if (std::abs(strength - sharpenHookStrength_) < 0.001)
        return;
    sharpenHookStrength_ = strength;
    if (sharpenHook_) {
        pl_mpv_user_shader_destroy(&sharpenHook_);
        sharpenHook_ = nullptr;
    }
    if (strength <= 0.01 || !vk_)
        return;

    // mpv 用户着色器语法：在 OUTPUT 阶段（缩放 + 色彩管理之后）就地做 4 邻域反锐化掩模。
    // 放在 MAIN（源分辨率）会被后续缩小抹平，窗口小于视频时几乎看不出效果。
    // 注意：OUTPUT/PRE_OUTPUT 等阶段不可缩放，不能带 //!SAVE + //!WIDTH/HEIGHT，
    // 否则 libplacebo 会静默跳过这个钩子（实测过）。
    const std::string shader =
        "//!DESC cpap sharpen\n"
        "//!HOOK OUTPUT\n"
        "//!BIND HOOKED\n"
        "vec4 hook() {\n"
        "    vec4 c = HOOKED_texOff(vec2(0.0, 0.0));\n"
        "    vec4 blur = 0.25 * (HOOKED_texOff(vec2(1.0, 0.0)) + HOOKED_texOff(vec2(-1.0, 0.0)) +\n"
        "                        HOOKED_texOff(vec2(0.0, 1.0)) + HOOKED_texOff(vec2(0.0, -1.0)));\n"
        "    vec3 rgb = c.rgb + (c.rgb - blur.rgb) * float(" + std::to_string(strength) + ");\n"
        "    return vec4(max(rgb, vec3(0.0)), c.a);\n"
        "}\n";

    sharpenHook_ = pl_mpv_user_shader_parse(vk_->gpu(), shader.c_str(), shader.size());    if (!sharpenHook_)
        qWarning("[cpap] 锐化着色器解析失败，已跳过（sharpen=%.2f）", strength);
    else
        qInfo("[cpap] 锐化着色器已启用 sharpen=%.2f hook=%p", strength,
              static_cast<const void*>(sharpenHook_));
}

void PlaceboRenderer::flushCache()
{
    if (renderer_)
        pl_renderer_flush_cache(renderer_);
}

bool PlaceboRenderer::readbackRgba8(std::vector<uint8_t>* rgba, int* width, int* height,
                                      std::string* err)
{
    if (!target_ || !vk_) {
        if (err)
            *err = "没有可回读的渲染目标";
        return false;
    }

    pl_gpu gpu = vk_->gpu();
    const int w = target_->params.w;
    const int h = target_->params.h;
    const bool isFloat = target_->params.format->type == PL_FMT_FLOAT;
    const size_t bytesPerPixel = isFloat ? 8 : 4;
    std::vector<uint8_t> raw(size_t(w) * size_t(h) * bytesPerPixel);
    pl_tex_transfer_params xfer = {};
    xfer.tex = target_;
    xfer.row_pitch = size_t(w) * bytesPerPixel;
    xfer.ptr = raw.data();
    if (!pl_tex_download(gpu, &xfer)) {
        if (err)
            *err = "回读渲染目标失败";
        return false;
    }

    if (!isFloat) {
        // SDR 快速路径：目标就是 RGBA8 UNORM，直接搬字节（逐像素转换会慢 20 倍）。
        rgba->resize(raw.size());
        std::memcpy(rgba->data(), raw.data(), raw.size());
        if (width)
            *width = w;
        if (height)
            *height = h;
        return true;
    }

    rgba->resize(size_t(w) * size_t(h) * 4);
    for (size_t i = 0; i < size_t(w) * size_t(h); i++) {
        const float* px = reinterpret_cast<const float*>(raw.data()) + i * 4;
        for (int c = 0; c < 3; c++) {
            const float v = std::min(1.0f, std::max(0.0f, px[c]));
            (*rgba)[i * 4 + size_t(c)] = uint8_t(std::lround(v * 255.0f));
        }
        (*rgba)[i * 4 + 3] = 255;
    }

    if (width)
        *width = w;
    if (height)
        *height = h;
    return true;
}

bool PlaceboRenderer::readbackFrame(std::vector<uint8_t>* data, int* width, int* height,
                                      PixelFormat* format, std::string* err)
{
    if (!target_ || !vk_) {
        if (err)
            *err = "没有可回读的渲染目标";
        return false;
    }

    pl_gpu gpu = vk_->gpu();
    const int w = target_->params.w;
    const int h = target_->params.h;
    const bool isFloat = target_->params.format->type == PL_FMT_FLOAT;
    const size_t bytesPerPixel = isFloat ? 8 : 4;

    data->resize(size_t(w) * size_t(h) * bytesPerPixel);
    pl_tex_transfer_params xfer = {};
    xfer.tex = target_;
    xfer.row_pitch = size_t(w) * bytesPerPixel;
    xfer.ptr = data->data();
    if (!pl_tex_download(gpu, &xfer)) {
        if (err)
            *err = "回读渲染目标失败";
        return false;
    }

    if (width)
        *width = w;
    if (height)
        *height = h;
    if (format)
        *format = isFloat ? PixelFormat::Rgba16F : PixelFormat::Rgba8;
    return true;
}

void PlaceboRenderer::releasePlanes()
{
    if (!vk_)
        return;
    pl_gpu gpu = vk_->gpu();
    for (auto& tex : planeTex_) {
        if (tex)
            pl_tex_destroy(gpu, &tex);
    }
    for (auto& tex : overlayTex_) {
        if (tex)
            pl_tex_destroy(gpu, &tex);
    }
    for (auto& rev : overlayRevision_)
        rev = 0;
}

} // namespace cpap::pipeline











