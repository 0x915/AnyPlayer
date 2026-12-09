// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/ffmpeg/ffmpeg_decoder.h"

#include <chrono>
#include <cstdio>
#include <thread>

#include "pipeline/ffmpeg/ffmpeg_common.h"
#include "pipeline/ffmpeg/hw_device_factory.h"
#include "pipeline/ffmpeg/ffmpeg_demuxer.h"
#include "pipeline/ffmpeg/hw_preference.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/hwcontext.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

namespace cpap::pipeline {

namespace {

/// 硬解/软解帧上的色彩信息可能只有部分字段（硬解往往不带 VUI），
/// 缺的部分用码流级信息兜底；码流也没标（很常见）就按 HD 惯例猜 BT.709。
void applyColorFallback(ColorInfo* color, const ColorInfo& fallback)
{
    if (color->transfer == int(AVCOL_TRC_UNSPECIFIED))
        color->transfer = fallback.transfer;
    if (color->primaries == int(AVCOL_PRI_UNSPECIFIED))
        color->primaries = fallback.primaries;
    if (color->matrix == int(AVCOL_SPC_UNSPECIFIED))
        color->matrix = fallback.matrix;
    color->fullRange = color->fullRange || fallback.fullRange;
    if (!color->hasHdrMetadata && fallback.hasHdrMetadata) {
        color->hasHdrMetadata = true;
        color->maxContentLightLevel = fallback.maxContentLightLevel;
        color->maxFrameAverageLightLevel = fallback.maxFrameAverageLightLevel;
        color->maxLuminance = fallback.maxLuminance;
        color->minLuminance = fallback.minLuminance;
    }
    // 完全未标注：BT.709 是最安全的猜测（libplacebo 的 UNKNOWN 会退化成
    // 无标注处理，色彩转换/色调映射都拿不到正确的输入特性）。
    if (color->transfer == int(AVCOL_TRC_UNSPECIFIED))
        color->transfer = AVCOL_TRC_BT709;
    if (color->primaries == int(AVCOL_PRI_UNSPECIFIED))
        color->primaries = AVCOL_PRI_BT709;
    if (color->matrix == int(AVCOL_SPC_UNSPECIFIED))
        color->matrix = AVCOL_SPC_BT709;
}

int hwTypeFor(ffmpeg::PlatformHw hw)
{
    switch (hw) {
    case ffmpeg::PlatformHw::D3D11Va: return AV_HWDEVICE_TYPE_D3D11VA;
    case ffmpeg::PlatformHw::MediaCodec: return AV_HWDEVICE_TYPE_MEDIACODEC;
    case ffmpeg::PlatformHw::Vaapi: return AV_HWDEVICE_TYPE_VAAPI;
    case ffmpeg::PlatformHw::None: break;
    }
    return AV_HWDEVICE_TYPE_NONE;
}

const char* hwTypeName(int type)
{
    if (type == AV_HWDEVICE_TYPE_NONE)
        return "software";
    const char* name = av_hwdevice_get_type_name(AVHWDeviceType(type));
    return name ? name : "unknown";
}

bool codecSupportsHwDevice(const AVCodec* codec, int hwType)
{
    for (int i = 0;; i++) {
        const AVCodecHWConfig* cfg = avcodec_get_hw_config(codec, i);
        if (!cfg)
            return false;
        if (cfg->device_type == hwType && (cfg->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX))
            return true;
    }
}

/// 找到该 hwaccel 对应的硬件像素格式（如 AV_PIX_FMT_D3D11）。
int hwPixelFormat(const AVCodec* codec, int hwType)
{
    for (int i = 0;; i++) {
        const AVCodecHWConfig* cfg = avcodec_get_hw_config(codec, i);
        if (!cfg)
            break;
        if (cfg->device_type == hwType && (cfg->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX))
            return int(cfg->pix_fmt);
    }
    return int(AV_PIX_FMT_NONE);
}

/// FFmpeg hwaccel 的必需回调：必须明确选出硬件像素格式，否则解码器会在
/// 硬件帧与软件帧之间做出错误选择并崩溃（本机实测 0xC0000005）。
enum AVPixelFormat selectHwFormat(AVCodecContext* ctx, const enum AVPixelFormat* fmts)
{
    const auto* want = static_cast<const int*>(ctx->opaque);
    for (const AVPixelFormat* p = fmts; *p != AV_PIX_FMT_NONE; p++) {
        if (want && *p == *want)
            return *p;
    }
    return AV_PIX_FMT_NONE;
}

int frameBitDepth(const AVFrame* frame)
{
    const AVPixFmtDescriptor* desc = av_pix_fmt_desc_get(AVPixelFormat(frame->format));
    if (!desc)
        return 8;
    return desc->comp[0].depth > 0 ? desc->comp[0].depth : 8;
}

bool isHwFormat(int fmt)
{
    const AVPixFmtDescriptor* desc = av_pix_fmt_desc_get(AVPixelFormat(fmt));
    return desc && (desc->flags & AV_PIX_FMT_FLAG_HWACCEL);
}

} // namespace

FfmpegDecoder::FfmpegDecoder() = default;

FfmpegDecoder::~FfmpegDecoder()
{
    closeCodec();
}

bool FfmpegDecoder::open(const std::string& url, const DecoderConfig& cfg, std::string* err)
{
    closeCodec();
    demuxer_ = std::make_unique<FfmpegDemuxer>();

    std::string localErr;
    if (!demuxer_->open(url, &localErr)) {
        err_ = localErr;
        if (err)
            *err = err_;
        return false;
    }

    AVStream* stream = demuxer_->videoStream();
    if (!stream) {
        err_ = "文件没有视频流";
        if (err)
            *err = err_;
        return false;
    }

    return openCodec(stream, cfg, err);
}

bool FfmpegDecoder::openStream(FfmpegDemuxer& demuxer, const DecoderConfig& cfg, std::string* err)
{
    closeCodec();
    AVStream* stream = demuxer.videoStream();
    if (!stream) {
        err_ = "文件没有视频流";
        if (err)
            *err = err_;
        return false;
    }
    return openCodec(stream, cfg, err);
}

bool FfmpegDecoder::openCodec(AVStream* stream, const DecoderConfig& cfg, std::string* err)
{
    err_.clear();
    streamIndex_ = stream->index;
    tbNum_ = stream->time_base.num > 0 ? stream->time_base.num : 1;
    tbDen_ = stream->time_base.den > 0 ? stream->time_base.den : 1000;

    const AVCodec* codec = avcodec_find_decoder(stream->codecpar->codec_id);
    if (!codec) {
        err_ = std::string("找不到解码器：") + avcodec_get_name(stream->codecpar->codec_id);
        if (err)
            *err = err_;
        return false;
    }

    // 解码面（doc/17 §6.1）：只走平台 hwaccel → 软件兜底。
    // Vulkan 不参与解码，它只承担画面算法（libplacebo），平台硬件帧经
    // IFrameBridge 变成 VkImage 再交给渲染器（S2/S4/S5）。
    std::string detail;
    if (cfg.preferHardware) {
        const int hwType = hwTypeFor(ffmpeg::platformPreferredHw());
        if (hwType != AV_HWDEVICE_TYPE_NONE) {
            std::string why;
            if (tryOpen(stream, codec, hwType, cfg, &why)) {
                kind_ = DecoderKind::FFmpegHw;
                hwTag_ = hwTypeName(hwType);
                return true;
            }
            detail = std::string(hwTypeName(hwType)) + ": " + why;
        }
    }

    if (!tryOpen(stream, codec, AV_HWDEVICE_TYPE_NONE, cfg, &detail)) {
        err_ = "无法打开解码器（" + detail + "）";
        if (err)
            *err = err_;
        closeCodec();
        return false;
    }

    kind_ = DecoderKind::FFmpegSw;
    hwTag_ = "software";
    return true;
}

bool FfmpegDecoder::tryOpen(AVStream* stream, const AVCodec* codec, int hwType,
                            const DecoderConfig& cfg, std::string* detail)
{
    closeCodec();
    ctx_ = avcodec_alloc_context3(codec);
    if (!ctx_) {
        *detail = "内存不足";
        return false;
    }

    int rc = avcodec_parameters_to_context(ctx_, stream->codecpar);
    if (rc < 0) {
        *detail = "参数拷贝失败：" + ffmpeg::avErrorString(rc);
        closeCodec();
        return false;
    }

    ctx_->pkt_timebase = stream->time_base;
    if (cfg.maxBitDepth > 0 && ctx_->bits_per_raw_sample > cfg.maxBitDepth)
        ctx_->bits_per_raw_sample = cfg.maxBitDepth;

    // 码流级色彩信息（含 HDR10 静态元数据）：硬解帧上通常没有 VUI，用它兜底，
    // 否则渲染器会把 PQ/BT.2020 的 10bit 画面当 SDR 处理（发灰、暗、饱和度低）。
    streamColor_ = ffmpeg::colorInfoFromCodecParameters(stream->codecpar);
    ffmpeg::mergeHdrMetadataFromCodecParameters(stream->codecpar, &streamColor_);

    if (hwType != AV_HWDEVICE_TYPE_NONE) {
        if (!codecSupportsHwDevice(codec, hwType)) {
            *detail = "解码器不支持该 hwaccel";
            closeCodec();
            return false;
        }
        if (!plugHwDevice(stream, codec, hwType, cfg, detail)) {
            closeCodec();
            return false;
        }
        // 硬件帧直通：渲染器直接消费平台句柄，不做 CPU 拷贝。
        passthroughHw_ = cfg.passthroughHwFrames;
    } else {
        ctx_->thread_count = cfg.threads;
        ctx_->thread_type = cfg.lowLatency ? 0 : FF_THREAD_FRAME | FF_THREAD_SLICE;
    }

    rc = avcodec_open2(ctx_, codec, nullptr);
    if (rc < 0) {
        *detail = "avcodec_open2 失败：" + ffmpeg::avErrorString(rc);
        closeCodec();
        return false;
    }

    decoded_ = av_frame_alloc();
    if (!decoded_) {
        *detail = "内存不足（AVFrame）";
        closeCodec();
        return false;
    }

    return true;
}

bool FfmpegDecoder::plugHwDevice(AVStream* stream, const AVCodec* codec, int hwType,
                                 const DecoderConfig& cfg, std::string* detail)
{
    (void)stream;

    int rc = 0;
    // 优先使用调用方提供的设备（Windows: 与渲染器同一个 ID3D11Device）。
    // 这样解码输出的 D3D11 纹理才能被同一个 libplacebo GPU 上下文直接采样。
    if (cfg.hwDevice && hwType == AV_HWDEVICE_TYPE_D3D11VA) {
        // 用渲染器的同一个设备解码（Windows: ID3D11Device），硬件帧才能零拷贝。
        std::string why;
        if (createHwDeviceFromNative(hwType, cfg.hwDevice, &hwDevice_, &why)) {
            rc = 0;
        } else {
            detail->assign(why);
            rc = av_hwdevice_ctx_create(&hwDevice_, AVHWDeviceType(hwType), nullptr, nullptr, 0);
            if (rc < 0) {
                *detail = "创建硬件设备失败：" + ffmpeg::avErrorString(rc);
                return false;
            }
        }
    } else {
        rc = av_hwdevice_ctx_create(&hwDevice_, AVHWDeviceType(hwType), nullptr, nullptr, 0);
        if (rc < 0) {
            *detail = "创建硬件设备失败：" + ffmpeg::avErrorString(rc);
            return false;
        }
    }
    hwPixFmt_ = hwPixelFormat(codec, hwType);
    if (hwPixFmt_ == int(AV_PIX_FMT_NONE)) {
        *detail = "解码器没有对应的硬件像素格式";
        return false;
    }

    ctx_->hw_device_ctx = av_buffer_ref(hwDevice_);
    // 必须显式指定 get_format，否则解码器拿不到硬件像素格式（会崩溃）。
    ctx_->opaque = &hwPixFmt_;
    ctx_->get_format = &selectHwFormat;
    return true;
}

bool FfmpegDecoder::sendPacket(const void* packet)
{
    if (!ctx_)
        return false;

    const AVPacket* pkt = nullptr;
    if (packet) {
        const auto* cp = static_cast<const Packet*>(packet);
        // 解封装器可能同时输出音视频；只把本解码器负责的那条流送进去。
        if (streamIndex_ >= 0 && cp->streamIndex != streamIndex_)
            return true;
        pkt = cp->data ? static_cast<const AVPacket*>(cp->data.get()) : nullptr;
    }

    // 输入队列可能已满（AVERROR(EAGAIN)）：先把已解码的帧取出暂存，
    // 再重试送包。**绝不能丢包**：丢一个包就会让后续帧缺参考帧
    // （HEVC 上表现为 "Could not find ref with POC …" 并卡住好几秒）。
    int spin = 0;
    for (;;) {
        const int rc = avcodec_send_packet(ctx_, pkt);
        if (rc == 0)
            break;
        if (rc == AVERROR_EOF)
            break;
        if (rc != AVERROR(EAGAIN)) {
            err_ = "送包失败：" + ffmpeg::avErrorString(rc);
            return false;
        }

        AVFrame* spare = av_frame_alloc();
        if (!spare)
            return false;
        const int rr = avcodec_receive_frame(ctx_, spare);
        if (rr == 0) {
            pending_.push_back(spare);
            spin = 0;
            continue;  // 腾出位置后重试送包
        }
        av_frame_free(&spare);
        if (rr != AVERROR(EAGAIN) && rr != AVERROR_EOF) {
            err_ = "取帧失败：" + ffmpeg::avErrorString(rr);
            return false;
        }
        // 暂时既送不进也取不出（帧线程还在解码中）：等一小会儿重试。
        if (++spin > 5000) {
            err_ = "解码器长时间无响应";
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

bool FfmpegDecoder::receiveFrame(DecodedFrame* out)
{
    if (!ctx_ || !decoded_ || !out)
        return false;
    *out = DecodedFrame{};

    // 优先消化送包时为了腾出输入队列而暂存的帧。
    if (!pending_.empty()) {
        AVFrame* queued = pending_.front();
        pending_.pop_front();
        const bool ok = decodeToOutput(queued, out);
        av_frame_free(&queued);
        return ok;
    }

    const int rc = avcodec_receive_frame(ctx_, decoded_);
    if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF)
        return false;
    if (rc < 0) {
        err_ = "取帧失败：" + ffmpeg::avErrorString(rc);
        return false;
    }

    // decodeToOutput() 内部会按需下载硬件帧，并把帧引用交给 DecodedFrame::keepAlive。
    // 这里**不能**再额外调一次 toCpuFrame()：那会克隆出一帧（约 3MB@1080p、25MB@4K）
    // 却没人释放——表现为「内存每秒涨一帧大小」。
    const bool ok = decodeToOutput(decoded_, out);
    av_frame_unref(decoded_);
    return ok;
}

bool FfmpegDecoder::decodeToOutput(AVFrame* src, DecodedFrame* out)
{
    // 硬件帧直通：把平台句柄原样交给渲染器，不做 CPU 下载。
    if (passthroughHw_ && isHwFormat(src->format) && src->data[0]) {
        const auto* fctx = src->hw_frames_ctx
                               ? reinterpret_cast<const AVHWFramesContext*>(src->hw_frames_ctx->data)
                               : nullptr;
        const int swFormat = fctx ? int(fctx->sw_format) : int(AV_PIX_FMT_NV12);
        out->memory = FrameMemory::D3D11Texture;
        out->native.handle = src->data[0];
        out->native.arraySlice = int(reinterpret_cast<intptr_t>(src->data[1]));
        out->native.width = src->width;
        out->native.height = src->height;
        out->native.formatTag = swFormat;
        out->native.bitDepth = swFormat == AV_PIX_FMT_P010 ? 10 : 8;
        out->native.chromaShiftX = 1;
        out->native.chromaShiftY = 1;
        out->width = src->width;
        out->height = src->height;
        out->bitDepth = out->native.bitDepth;
        out->bitShift = swFormat == AV_PIX_FMT_P010 ? 6 : 0;
        out->color = ffmpeg::colorInfoFromFrame(src);
        applyColorFallback(&out->color, streamColor_);
        out->ptsMs = src->pts != AV_NOPTS_VALUE
                         ? av_rescale_q(src->pts, AVRational{tbNum_, tbDen_}, AVRational{1, 1000})
                         : 0;
        out->durationMs =
            src->duration > 0
                ? av_rescale_q(src->duration, AVRational{tbNum_, tbDen_}, AVRational{1, 1000})
                : 0;
        // 保持引用：硬件表面在渲染完成前不能被回收。
        AVFrame* keep = av_frame_alloc();
        if (keep && av_frame_ref(keep, src) == 0)
            out->keepAlive = std::shared_ptr<void>(keep, [](void* p) {
                AVFrame* f = static_cast<AVFrame*>(p);
                av_frame_free(&f);
            });
        return true;
    }

    AVFrame* resolved = nullptr;
    std::string why;
    if (!toCpuFrame(src, &resolved, &why)) {
        err_ = "帧转换失败：" + why;
        return false;
    }

    const int64_t ptsMs = src->pts != AV_NOPTS_VALUE
                              ? av_rescale_q(src->pts, AVRational{tbNum_, tbDen_}, AVRational{1, 1000})
                              : 0;
    const int64_t durMs = src->duration > 0
                              ? av_rescale_q(src->duration, AVRational{tbNum_, tbDen_},
                                             AVRational{1, 1000})
                              : 0;

    ffmpeg::fillDecodedFrame(resolved, ptsMs, durMs, out);
    applyColorFallback(&out->color, streamColor_);
    out->bitDepth = frameBitDepth(resolved);
    return true;
}

bool FfmpegDecoder::toCpuFrame(AVFrame* src, AVFrame** out, std::string* err)
{
    AVFrame* frame = src;

    if (isHwFormat(src->format)) {
        if (!transferred_)
            transferred_ = av_frame_alloc();
        if (!transferred_) {
            *err = "内存不足（中转帧）";
            return false;
        }
        av_frame_unref(transferred_);
        const int rc = av_hwframe_transfer_data(transferred_, src, 0);
        if (rc < 0) {
            *err = "硬件帧下载失败：" + ffmpeg::avErrorString(rc);
            return false;
        }
        frame = transferred_;
    }

    DecodedFrame probe;
    if (ffmpeg::fillPlanesFromFrame(frame, &probe)) {
        // 需要一份独立的引用：解码器会复用 src 的缓冲。
        AVFrame* clone = av_frame_alloc();
        if (!clone) {
            *err = "内存不足（克隆帧）";
            return false;
        }
        const int rc = av_frame_ref(clone, frame);
        if (rc < 0) {
            av_frame_free(&clone);
            *err = "帧引用失败：" + ffmpeg::avErrorString(rc);
            return false;
        }
        *out = clone;
        return true;
    }

    // 兜底：转成可被渲染器直接接受的平面格式（NV12/p010 之外的罕见布局）。
    const int depth = frameBitDepth(frame);
    const AVPixelFormat dstFmt = depth > 8 ? AV_PIX_FMT_YUV444P16LE : AV_PIX_FMT_YUV444P;
    sws_ = sws_getCachedContext(sws_, frame->width, frame->height,
                                AVPixelFormat(frame->format), frame->width, frame->height,
                                dstFmt, SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!sws_) {
        *err = "无法创建像素格式转换器";
        return false;
    }

    AVFrame* dst = av_frame_alloc();
    if (!dst) {
        *err = "内存不足（转换帧）";
        return false;
    }
    dst->format = dstFmt;
    dst->width = frame->width;
    dst->height = frame->height;
    if (av_frame_get_buffer(dst, 0) < 0) {
        av_frame_free(&dst);
        *err = "分配转换帧失败";
        return false;
    }

    sws_scale(sws_, frame->data, frame->linesize, 0, frame->height, dst->data, dst->linesize);
    if (!ffmpeg::fillPlanesFromFrame(dst, &probe)) {
        av_frame_free(&dst);
        *err = "不支持的像素格式";
        return false;
    }

    *out = dst;
    return true;
}

void FfmpegDecoder::flush()
{
    for (AVFrame* f : pending_)
        av_frame_free(&f);
    pending_.clear();
    if (ctx_)
        avcodec_flush_buffers(ctx_);
}

void FfmpegDecoder::closeCodec()
{
    for (AVFrame* f : pending_)
        av_frame_free(&f);
    pending_.clear();
    if (decoded_) {
        av_frame_free(&decoded_);
        decoded_ = nullptr;
    }
    if (transferred_) {
        av_frame_free(&transferred_);
        transferred_ = nullptr;
    }
    if (sws_) {
        sws_freeContext(sws_);
        sws_ = nullptr;
    }
    if (ctx_) {
        avcodec_free_context(&ctx_);
        ctx_ = nullptr;
    }
    if (hwDevice_) {
        av_buffer_unref(&hwDevice_);
        hwDevice_ = nullptr;
    }
    kind_ = DecoderKind::None;
    hwTag_ = "software";
    hwPixFmt_ = int(AV_PIX_FMT_NONE);
}

} // namespace cpap::pipeline








