// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/ffmpeg/ffmpeg_common.h"

#include <cmath>
#include <cstdio>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/mastering_display_metadata.h>
#include <libavutil/pixdesc.h>
}

namespace cpap::pipeline::ffmpeg {

std::string avErrorString(int err)
{
    char buf[AV_ERROR_MAX_STRING_SIZE] = {0};
    if (av_strerror(err, buf, sizeof(buf)) < 0)
        std::snprintf(buf, sizeof(buf), "ffmpeg error %d", err);
    return std::string(buf);
}

ColorInfo colorInfoFromCodecParameters(const AVCodecParameters* par)
{
    ColorInfo c;
    if (!par)
        return c;

    if (par->color_primaries != AVCOL_PRI_UNSPECIFIED)
        c.primaries = int(par->color_primaries);
    if (par->color_trc != AVCOL_TRC_UNSPECIFIED)
        c.transfer = int(par->color_trc);
    if (par->color_space != AVCOL_SPC_UNSPECIFIED)
        c.matrix = int(par->color_space);
    if (par->color_range == AVCOL_RANGE_JPEG)
        c.fullRange = true;

    if (par->bits_per_raw_sample > 8)
        c.referenceWhiteNits = 100.0;

    mergeHdrMetadataFromCodecParameters(par, &c);
    return c;
}

void mergeHdrMetadataFromCodecParameters(const AVCodecParameters* par, ColorInfo* color)
{
    if (!par || !color)
        return;

    const AVPacketSideData* sd = par->coded_side_data;
    for (int i = 0; i < par->nb_coded_side_data; i++) {
        switch (sd[i].type) {
        case AV_PKT_DATA_MASTERING_DISPLAY_METADATA: {
            if (sd[i].size < int(sizeof(AVMasteringDisplayMetadata)))
                break;
            const auto* m = reinterpret_cast<const AVMasteringDisplayMetadata*>(sd[i].data);
            if (m->has_luminance) {
                color->maxLuminance = av_q2d(m->max_luminance);
                color->minLuminance = av_q2d(m->min_luminance);
                color->hasHdrMetadata = true;
            }
            break;
        }
        case AV_PKT_DATA_CONTENT_LIGHT_LEVEL: {
            if (sd[i].size < int(sizeof(AVContentLightMetadata)))
                break;
            const auto* cl = reinterpret_cast<const AVContentLightMetadata*>(sd[i].data);
            color->maxContentLightLevel = double(cl->MaxCLL);
            color->maxFrameAverageLightLevel = double(cl->MaxFALL);
            color->hasHdrMetadata = true;
            break;
        }
        default:
            break;
        }
    }
}

ColorInfo colorInfoFromFrame(const AVFrame* frame)
{
    ColorInfo c;
    if (!frame)
        return c;

    if (frame->color_primaries != AVCOL_PRI_UNSPECIFIED)
        c.primaries = int(frame->color_primaries);
    if (frame->color_trc != AVCOL_TRC_UNSPECIFIED)
        c.transfer = int(frame->color_trc);
    if (frame->colorspace != AVCOL_SPC_UNSPECIFIED)
        c.matrix = int(frame->colorspace);
    if (frame->color_range == AVCOL_RANGE_JPEG)
        c.fullRange = true;

    if (const AVFrameSideData* sd =
            av_frame_get_side_data(frame, AV_FRAME_DATA_MASTERING_DISPLAY_METADATA)) {
        const auto* m = reinterpret_cast<const AVMasteringDisplayMetadata*>(sd->data);
        if (m->has_luminance) {
            c.maxLuminance = av_q2d(m->max_luminance);
            c.minLuminance = av_q2d(m->min_luminance);
            c.hasHdrMetadata = true;
        }
    }
    if (const AVFrameSideData* sd =
            av_frame_get_side_data(frame, AV_FRAME_DATA_CONTENT_LIGHT_LEVEL)) {
        const auto* cl = reinterpret_cast<const AVContentLightMetadata*>(sd->data);
        c.maxContentLightLevel = double(cl->MaxCLL);
        c.maxFrameAverageLightLevel = double(cl->MaxFALL);
        c.hasHdrMetadata = true;
    }
    return c;
}

bool fillPlanesFromFrame(const AVFrame* frame, DecodedFrame* out)
{
    if (!frame || !out)
        return false;

    const AVPixFmtDescriptor* desc = av_pix_fmt_desc_get(AVPixelFormat(frame->format));
    if (!desc)
        return false;
    if (desc->flags & (AV_PIX_FMT_FLAG_BITSTREAM | AV_PIX_FMT_FLAG_PAL | AV_PIX_FMT_FLAG_HWACCEL))
        return false;
    // 大端 16 位样本需要额外处理移位，S1 直接退到 swscale 兜底。
    if (desc->flags & AV_PIX_FMT_FLAG_BE)
        return false;

    out->numPlanes = 0;
    const int planeCount = av_pix_fmt_count_planes(AVPixelFormat(frame->format));
    if (planeCount <= 0 || planeCount > 4)
        return false;

    for (int p = 0; p < planeCount; p++) {
        PlaneInfo& pi = out->planes[out->numPlanes];
        pi = PlaneInfo{};

        int comps = 0;
        size_t pixelStride = 0;
        for (int c = 0; c < desc->nb_components; c++) {
            const AVComponentDescriptor& cd = desc->comp[c];
            if (cd.plane != p)
                continue;

            // depth 是有效位数，容器按字节向上取整。
            // 注意：FFmpeg 描述符里的 step / offset 单位都是「字节」
            //（P010 的 V 是 step=4、offset=2），不是元素个数。
            const int elemBits = ((cd.depth + 7) / 8) * 8;
            pi.bits[comps] = elemBits;
            pi.shifts[comps] = cd.offset * 8;
            const size_t stride = size_t(cd.step);
            if (stride > pixelStride)
                pixelStride = stride;
            comps++;
        }
        if (!comps)
            continue;

        pi.components = comps;
        pi.pixelStride = pixelStride;
        pi.data = frame->data[p];
        pi.rowStride = size_t(std::abs(frame->linesize[p]));
        if (!pi.data || !pi.rowStride)
            return false;

        const int shiftX = (p == 1 || p == 2) ? desc->log2_chroma_w : 0;
        const int shiftY = (p == 1 || p == 2) ? desc->log2_chroma_h : 0;
        pi.chromaShiftX = shiftX;
        pi.chromaShiftY = shiftY;
        pi.width = shiftX ? (frame->width >> shiftX) : frame->width;
        pi.height = shiftY ? (frame->height >> shiftY) : frame->height;

        out->numPlanes++;
    }

    return out->numPlanes > 0;
}

void fillDecodedFrame(AVFrame* owned, int64_t ptsMs, int64_t durationMs, DecodedFrame* out)
{
    *out = DecodedFrame{};
    if (!owned)
        return;

    out->memory = FrameMemory::Cpu;
    out->width = owned->width;
    out->height = owned->height;
    out->codedWidth = owned->width;
    out->codedHeight = owned->height;
    out->bitDepth = owned->format >= 0
                        ? av_pix_fmt_desc_get(AVPixelFormat(owned->format))->comp[0].depth
                        : 8;
    if (const AVPixFmtDescriptor* desc = av_pix_fmt_desc_get(AVPixelFormat(owned->format)))
        out->bitShift = desc->comp[0].shift;
    out->ptsMs = ptsMs;
    out->durationMs = durationMs;
    out->color = colorInfoFromFrame(owned);
    fillPlanesFromFrame(owned, out);

    out->keepAlive = std::shared_ptr<void>(owned, [](void* p) {
        AVFrame* f = static_cast<AVFrame*>(p);
        av_frame_free(&f);
    });
}

} // namespace cpap::pipeline::ffmpeg
