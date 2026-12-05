// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/ffmpeg/ffmpeg_subtitle_decoder.h"

#include <algorithm>
#include <cstring>

#include "pipeline/ffmpeg/ffmpeg_common.h"
#include "pipeline/ffmpeg/ffmpeg_demuxer.h"
#include "pipeline/subtitle/ass_script.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/mem.h>
}

namespace cpap::pipeline {

namespace {

bool isBitmapCodec(AVCodecID id)
{
    switch (id) {
    case AV_CODEC_ID_HDMV_PGS_SUBTITLE:
    case AV_CODEC_ID_DVB_SUBTITLE:
    case AV_CODEC_ID_DVD_SUBTITLE:
    case AV_CODEC_ID_XSUB:
        return true;
    default:
        return false;
    }
}

/// 明文 → ASS 文本：花括号要转义，换行用 \N。
std::string escapeAssText(const char* text)
{
    std::string out;
    if (!text)
        return out;
    for (const char* p = text; *p; p++) {
        const char c = *p;
        if (c == '\n' || c == '\r') {
            if (c == '\r' && p[1] == '\n')
                p++;
            if (!out.empty() && out.back() != '\n')
                out += "\\N";
            continue;
        }
        if (c == '{' || c == '}')
            out += '\\';
        out += c;
    }
    return out;
}

} // namespace

FfmpegSubtitleDecoder::FfmpegSubtitleDecoder() = default;

FfmpegSubtitleDecoder::~FfmpegSubtitleDecoder()
{
    close();
}

bool FfmpegSubtitleDecoder::openStream(const FfmpegDemuxer& demuxer, int streamIndex,
                                       std::string* err)
{
    close();
    AVStream* st = demuxer.streamAt(streamIndex);
    if (!st) {
        if (err)
            *err = "字幕流不存在";
        return false;
    }
    const AVCodecParameters* par = st->codecpar;
    if (par->codec_type != AVMEDIA_TYPE_SUBTITLE) {
        if (err)
            *err = "流不是字幕";
        return false;
    }

    const AVCodec* codec = avcodec_find_decoder(par->codec_id);
    if (!codec) {
        if (err)
            *err = "没有可用的字幕解码器";
        return false;
    }

    ctx_ = avcodec_alloc_context3(codec);
    if (!ctx_) {
        if (err)
            *err = "字幕解码器内存不足";
        return false;
    }
    if (avcodec_parameters_to_context(ctx_, par) < 0) {
        if (err)
            *err = "字幕解码参数复制失败";
        close();
        return false;
    }
    ctx_->pkt_timebase = st->time_base;
    if (avcodec_open2(ctx_, codec, nullptr) < 0) {
        if (err)
            *err = "打开字幕解码器失败";
        close();
        return false;
    }

    streamIndex_ = streamIndex;
    ass_ = par->codec_id == AV_CODEC_ID_ASS || par->codec_id == AV_CODEC_ID_SSA;
    bitmap_ = isBitmapCodec(par->codec_id);
    if (ass_ && ctx_->subtitle_header && ctx_->subtitle_header_size > 0)
        header_.assign(reinterpret_cast<const char*>(ctx_->subtitle_header),
                       size_t(ctx_->subtitle_header_size));
    return true;
}

void FfmpegSubtitleDecoder::close()
{
    if (ctx_) {
        avcodec_free_context(&ctx_);
        ctx_ = nullptr;
    }
    streamIndex_ = -1;
    ass_ = bitmap_ = false;
    header_.clear();
    events_.clear();
    hasPending_ = false;
    pending_ = SubtitleEvent{};
    pendingPts_ = -1;
    readOrder_ = 0;
    lastEnd_ = 0;
}

std::string FfmpegSubtitleDecoder::buildScript(const SubtitleStyle& style) const
{
    return buildAssScript(style, events_);
}

void FfmpegSubtitleDecoder::emitPending(std::vector<SubtitleEvent>* out)
{
    if (!hasPending_)
        return;
    hasPending_ = false;
    if (pending_.durationMs <= 0)
        pending_.durationMs = 2000;
    events_.push_back(pending_);
    if (out)
        out->push_back(pending_);
    lastEnd_ = pending_.startMs + pending_.durationMs;
    pending_ = SubtitleEvent{};
}

void FfmpegSubtitleDecoder::collect(AVSubtitle* sub, const Packet& packet,
                                    std::vector<SubtitleEvent>* out)
{
    if (!sub || sub->num_rects == 0)
        return;

    int64_t startMs = 0;
    if (sub->pts != AV_NOPTS_VALUE)
        startMs = sub->pts / (AV_TIME_BASE / 1000);
    else
        startMs = packet.ptsMs;

    for (unsigned i = 0; i < sub->num_rects; i++) {
        const AVSubtitleRect* rect = sub->rects[i];
        if (!rect)
            continue;

        std::string chunk;
        if (rect->type == SUBTITLE_ASS && rect->ass) {
            chunk = rect->ass;
        } else if (rect->type == SUBTITLE_TEXT && rect->text) {
            // 明文：补成 Matroska 的事件字段，样式交给我们的 Default 样式。
            char prefix[48];
            std::snprintf(prefix, sizeof prefix, "%u,0,Default,,0,0,0,,", readOrder_++);
            chunk = prefix;
            chunk += escapeAssText(rect->text);
        } else {
            continue;   // 位图字幕：不支持
        }
        if (chunk.empty())
            continue;

        // 时间轴：优先用包时长（Matroska 字幕块带 BlockDuration），
        // 没有就等下一个事件来确定，避免 0 时长导致字幕不显示。
        int64_t duration = packet.durationMs;
        if (duration <= 0 && sub->end_display_time > sub->start_display_time)
            duration = int64_t(sub->end_display_time - sub->start_display_time);

        if (hasPending_ && pending_.durationMs <= 0) {
            const int64_t inferred = startMs - pending_.startMs;
            pending_.durationMs = inferred > 0 ? inferred : 2000;
        }
        emitPending(out);

        pending_ = SubtitleEvent{};
        pending_.startMs = startMs;
        pending_.durationMs = duration > 0 ? duration : 0;
        pending_.chunk = std::move(chunk);
        hasPending_ = true;
        pendingPts_ = startMs;

        if (duration > 0) {
            // 时长已知：立即交付。
            emitPending(out);
        }
    }
}

bool FfmpegSubtitleDecoder::decode(const Packet& packet, std::vector<SubtitleEvent>* out)
{
    if (!ctx_ || !packet.data)
        return false;
    auto* pkt = static_cast<AVPacket*>(packet.data.get());

    AVSubtitle sub{};
    int got = 0;
    const int rc = avcodec_decode_subtitle2(ctx_, &sub, &got, pkt);
    if (rc < 0) {
        // 坏包不该让整个播放停下：跳过并继续。
        return false;
    }
    if (got) {
        collect(&sub, packet, out);
        avsubtitle_free(&sub);
        return true;
    }
    return false;
}

void FfmpegSubtitleDecoder::flush(std::vector<SubtitleEvent>* out)
{
    if (ctx_)
        avcodec_flush_buffers(ctx_);
    emitPending(out);
}

void FfmpegSubtitleDecoder::clearEvents()
{
    events_.clear();
    hasPending_ = false;
    pending_ = SubtitleEvent{};
    pendingPts_ = -1;
    readOrder_ = 0;
    lastEnd_ = 0;
}

} // namespace cpap::pipeline



