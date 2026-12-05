// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/ffmpeg/ffmpeg_audio_decoder.h"

#include <algorithm>
#include <cstring>

#include "pipeline/ffmpeg/ffmpeg_common.h"
#include "pipeline/ffmpeg/ffmpeg_demuxer.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libavutil/samplefmt.h>
#include <libswresample/swresample.h>
}

namespace cpap::pipeline {

FfmpegAudioDecoder::FfmpegAudioDecoder() = default;

FfmpegAudioDecoder::~FfmpegAudioDecoder()
{
    close();
}

bool FfmpegAudioDecoder::open(FfmpegDemuxer& demuxer, int outSampleRate, int outChannels,
                              std::string* err)
{
    close();

    AVStream* stream = demuxer.audioStream();
    if (!stream) {
        if (err)
            *err = "文件没有音频流";
        return false;
    }

    const AVCodec* codec = avcodec_find_decoder(stream->codecpar->codec_id);
    if (!codec) {
        if (err)
            *err = "找不到音频解码器";
        return false;
    }

    ctx_ = avcodec_alloc_context3(codec);
    if (!ctx_ || avcodec_parameters_to_context(ctx_, stream->codecpar) < 0) {
        if (err)
            *err = "音频解码器初始化失败";
        close();
        return false;
    }
    ctx_->pkt_timebase = stream->time_base;
    if (avcodec_open2(ctx_, codec, nullptr) < 0) {
        if (err)
            *err = "avcodec_open2 失败（音频）";
        close();
        return false;
    }

    decoded_ = av_frame_alloc();
    streamIndex_ = stream->index;
    outSampleRate_ = outSampleRate > 0 ? outSampleRate : ctx_->sample_rate;
    outChannels_ = outChannels > 0 ? outChannels : ctx_->ch_layout.nb_channels;

    source_.sampleRate = ctx_->sample_rate;
    source_.channels = ctx_->ch_layout.nb_channels;
    source_.sampleFormat = AudioSampleFormat::F32;

    // 重采样到输出设备的格式（float32 交错）。
    AVChannelLayout outLayout{};
    av_channel_layout_default(&outLayout, outChannels_);
    const int rc = swr_alloc_set_opts2(
        &swr_, &outLayout, AV_SAMPLE_FMT_FLT, outSampleRate_,
        &ctx_->ch_layout, ctx_->sample_fmt, ctx_->sample_rate, 0, nullptr);
    av_channel_layout_uninit(&outLayout);
    if (rc < 0 || !swr_ || swr_init(swr_) < 0) {
        if (err)
            *err = "重采样器初始化失败";
        close();
        return false;
    }

    return true;
}

void FfmpegAudioDecoder::sendPacket(const void* packet)
{
    if (!ctx_)
        return;
    const auto* p = static_cast<const Packet*>(packet);
    if (!p || p->streamIndex != streamIndex_)
        return;
    const AVPacket* pkt = p->data ? static_cast<const AVPacket*>(p->data.get()) : nullptr;
    avcodec_send_packet(ctx_, pkt);
}

bool FfmpegAudioDecoder::receive(float* out, int outCapacityFrames, int* gotFrames)
{
    if (!ctx_ || !decoded_ || !out || !gotFrames)
        return false;
    *gotFrames = 0;

    const int rc = avcodec_receive_frame(ctx_, decoded_);
    if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF)
        return false;
    if (rc < 0)
        return false;

    const bool ok = convert(decoded_, out, outCapacityFrames, gotFrames);
    av_frame_unref(decoded_);
    return ok;
}

bool FfmpegAudioDecoder::convert(AVFrame* frame, float* out, int outCapacityFrames,
                                 int* gotFrames)
{
    if (!swr_)
        return false;

    uint8_t* outData[1] = {reinterpret_cast<uint8_t*>(out)};
    const int converted = swr_convert(swr_, outData, outCapacityFrames,
                                      const_cast<const uint8_t**>(frame->extended_data),
                                      frame->nb_samples);
    if (converted < 0) {
        *gotFrames = 0;
        return false;
    }
    *gotFrames = converted;
    return true;
}

void FfmpegAudioDecoder::flush()
{
    if (ctx_)
        avcodec_flush_buffers(ctx_);
    if (swr_)
        swr_convert(swr_, nullptr, 0, nullptr, 0);
}

void FfmpegAudioDecoder::close()
{
    if (decoded_) {
        av_frame_free(&decoded_);
        decoded_ = nullptr;
    }
    if (swr_) {
        swr_free(&swr_);
        swr_ = nullptr;
    }
    if (ctx_) {
        avcodec_free_context(&ctx_);
        ctx_ = nullptr;
    }
    streamIndex_ = -1;
}

} // namespace cpap::pipeline
