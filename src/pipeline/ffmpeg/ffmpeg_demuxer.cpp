// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/ffmpeg/ffmpeg_demuxer.h"

#include <algorithm>
#include <cstdint>

#include "pipeline/ffmpeg/ffmpeg_common.h"

extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
#include <libavutil/imgutils.h>
}

namespace cpap::pipeline {

namespace {

int64_t toMs(int64_t value, AVRational tb)
{
    if (value == AV_NOPTS_VALUE)
        return 0;
    return av_rescale_q(value, tb, AVRational{1, 1000});
}

std::shared_ptr<void> wrapPacket(AVPacket* pkt)
{
    return std::shared_ptr<void>(pkt, [](void* p) {
        AVPacket* packet = static_cast<AVPacket*>(p);
        av_packet_free(&packet);
    });
}

int streamBitDepth(const AVCodecParameters* par)
{
    if (par->bits_per_raw_sample > 8)
        return par->bits_per_raw_sample;
    const AVPixFmtDescriptor* desc = av_pix_fmt_desc_get(AVPixelFormat(par->format));
    if (desc && desc->comp[0].depth > 8)
        return desc->comp[0].depth;
    return 8;
}

} // namespace

FfmpegDemuxer::FfmpegDemuxer() = default;

FfmpegDemuxer::~FfmpegDemuxer()
{
    close();
}

bool FfmpegDemuxer::open(const std::string& url, std::string* err)
{
    close();
    err_.clear();

    int rc = avformat_open_input(&fmt_, url.c_str(), nullptr, nullptr);
    if (rc < 0) {
        err_ = "无法打开媒体：" + ffmpeg::avErrorString(rc);
        if (err)
            *err = err_;
        return false;
    }

    rc = avformat_find_stream_info(fmt_, nullptr);
    if (rc < 0) {
        err_ = "无法读取流信息：" + ffmpeg::avErrorString(rc);
        if (err)
            *err = err_;
        close();
        return false;
    }

    info_ = MediaInfo{};
    info_.url = url;
    info_.container = fmt_->iformat && fmt_->iformat->name ? fmt_->iformat->name : "";
    info_.durationMs = fmt_->duration != AV_NOPTS_VALUE
                           ? fmt_->duration / (AV_TIME_BASE / 1000)
                           : 0;
    info_.startTimeMs = fmt_->start_time != AV_NOPTS_VALUE
                            ? fmt_->start_time / (AV_TIME_BASE / 1000)
                            : 0;
    info_.bitrate = fmt_->bit_rate;

    for (unsigned i = 0; i < fmt_->nb_streams; i++) {
        AVStream* st = fmt_->streams[i];
        const AVCodecParameters* par = st->codecpar;
        if (par->codec_type == AVMEDIA_TYPE_VIDEO) {
            VideoStreamInfo v;
            v.index = int(i);
            const AVCodec* codec = avcodec_find_decoder(par->codec_id);
            v.codec = codec && codec->name ? codec->name : avcodec_get_name(par->codec_id);
            const AVPixFmtDescriptor* desc = av_pix_fmt_desc_get(AVPixelFormat(par->format));
            v.pixelFormat = desc && desc->name ? desc->name : "";
            v.width = par->width;
            v.height = par->height;
            AVRational fr = av_guess_frame_rate(fmt_, st, nullptr);
            v.frameRate = fr.num > 0 ? av_q2d(fr) : 0.0;
            v.bitDepth = streamBitDepth(par);
            v.interlaced = par->field_order != AV_FIELD_PROGRESSIVE
                           && par->field_order != AV_FIELD_UNKNOWN;
            v.color = ffmpeg::colorInfoFromCodecParameters(par);
            info_.video.push_back(v);

            if (info_.defaultVideo < 0)
                info_.defaultVideo = int(info_.video.size()) - 1;
        } else if (par->codec_type == AVMEDIA_TYPE_AUDIO) {
            AudioStreamInfo a;
            a.index = int(i);
            const AVCodec* codec = avcodec_find_decoder(par->codec_id);
            a.codec = codec && codec->name ? codec->name : avcodec_get_name(par->codec_id);
            a.sampleRate = par->sample_rate;
            a.channels = par->ch_layout.nb_channels;
            a.bitDepth = par->bits_per_raw_sample;
            info_.audio.push_back(a);

            if (info_.defaultAudio < 0)
                info_.defaultAudio = int(info_.audio.size()) - 1;
        }
    }

    eof_ = false;
    selectStreams(info_.defaultVideo, info_.defaultAudio);
    return true;
}

void FfmpegDemuxer::selectStreams(int videoIndex, int audioIndex)
{
    selectedVideo_ = -1;
    selectedAudio_ = -1;

    if (videoIndex >= 0 && videoIndex < int(info_.video.size()))
        selectedVideo_ = info_.video[size_t(videoIndex)].index;
    if (audioIndex >= 0 && audioIndex < int(info_.audio.size()))
        selectedAudio_ = info_.audio[size_t(audioIndex)].index;

    videoStreamIndex_ = selectedVideo_;
    audioStreamIndex_ = selectedAudio_;
}

bool FfmpegDemuxer::readPacket(Packet* out)
{
    if (!fmt_ || !out)
        return false;
    *out = Packet{};

    AVPacket* pkt = av_packet_alloc();
    if (!pkt) {
        err_ = "内存不足（AVPacket）";
        return false;
    }

    for (;;) {
        int rc = av_read_frame(fmt_, pkt);
        if (rc == AVERROR_EOF) {
            eof_ = true;
            av_packet_free(&pkt);
            return false;
        }
        if (rc < 0) {
            err_ = "读取数据包失败：" + ffmpeg::avErrorString(rc);
            av_packet_free(&pkt);
            return false;
        }

        const int idx = pkt->stream_index;
        if (idx != selectedVideo_ && idx != selectedAudio_) {
            av_packet_unref(pkt);
            continue;
        }

        AVStream* st = fmt_->streams[idx];
        out->streamIndex = idx;
        out->ptsMs = toMs(pkt->pts, st->time_base);
        out->dtsMs = toMs(pkt->dts, st->time_base);
        out->durationMs = toMs(pkt->duration, st->time_base);
        out->keyframe = (pkt->flags & AV_PKT_FLAG_KEY) != 0;
        out->data = wrapPacket(pkt);
        return true;
    }
}

bool FfmpegDemuxer::seek(int64_t ptsMs)
{
    if (!fmt_)
        return false;

    const int streamIndex = selectedVideo_ >= 0 ? selectedVideo_ : selectedAudio_;
    if (streamIndex < 0)
        return false;

    AVStream* st = fmt_->streams[streamIndex];
    int64_t timestamp = av_rescale_q(ptsMs, AVRational{1, 1000}, st->time_base);
    int rc = avformat_seek_file(fmt_, streamIndex, INT64_MIN, timestamp, INT64_MAX, 0);
    if (rc < 0)
        rc = av_seek_frame(fmt_, streamIndex, timestamp,
                           AVSEEK_FLAG_BACKWARD | AVSEEK_FLAG_ANY);
    if (rc < 0) {
        err_ = "定位失败：" + ffmpeg::avErrorString(rc);
        return false;
    }

    eof_ = false;
    return true;
}

void FfmpegDemuxer::close()
{
    if (fmt_) {
        avformat_close_input(&fmt_);
        fmt_ = nullptr;
    }
    info_ = MediaInfo{};
    eof_ = false;
    selectedVideo_ = selectedAudio_ = -1;
    videoStreamIndex_ = audioStreamIndex_ = -1;
}

AVStream* FfmpegDemuxer::videoStream() const
{
    if (!fmt_ || selectedVideo_ < 0 || selectedVideo_ >= int(fmt_->nb_streams))
        return nullptr;
    return fmt_->streams[selectedVideo_];
}

AVStream* FfmpegDemuxer::audioStream() const
{
    if (!fmt_ || selectedAudio_ < 0 || selectedAudio_ >= int(fmt_->nb_streams))
        return nullptr;
    return fmt_->streams[selectedAudio_];
}

} // namespace cpap::pipeline

