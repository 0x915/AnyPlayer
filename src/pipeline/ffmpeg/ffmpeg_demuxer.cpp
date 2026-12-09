// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/ffmpeg/ffmpeg_demuxer.h"

#include <algorithm>
#include <cstdint>

#include "pipeline/ffmpeg/ffmpeg_common.h"
#include "cpap/pipeline/net_file.h"

extern "C" {
#include <libavformat/avformat.h>
#include <libavformat/avio.h>
#include <libavutil/dict.h>
#include <libavutil/imgutils.h>
#include <libavutil/mem.h>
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

int netReadCallback(void* opaque, uint8_t* buffer, int size)
{
    auto* source = static_cast<cpap::net::IFileSource*>(opaque);
    const int read = source->read(buffer, size);
    if (read < 0)
        return AVERROR(EIO);
    if (read == 0 && source->eof())
        return AVERROR_EOF;
    return read;
}

int64_t netSeekCallback(void* opaque, int64_t offset, int whence)
{
    auto* source = static_cast<cpap::net::IFileSource*>(opaque);
    if (whence & AVSEEK_SIZE)
        return source->size();
    whence &= ~AVSEEK_FORCE;
    const int64_t position = source->seek(offset, whence);
    return position < 0 ? AVERROR(EIO) : position;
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

    int rc = 0;
    if (cpap::net::needsCustomIo(url)) {
        std::string netError;
        const cpap::net::Url parsed = cpap::net::Url::parse(url, &netError);
        if (!parsed.valid) {
            err_ = "网络地址无效：" + netError;
            if (err)
                *err = err_;
            return false;
        }
        netSource_ = cpap::net::openSource(parsed, &netError);
        if (!netSource_) {
            err_ = "无法打开网络文件：" + netError;
            if (err)
                *err = err_;
            return false;
        }

        constexpr int kIoBufferSize = 256 * 1024;
        auto* ioBuffer = static_cast<uint8_t*>(av_malloc(kIoBufferSize));
        if (!ioBuffer) {
            err_ = "内存不足（网络 IO 缓冲）";
            if (err)
                *err = err_;
            netSource_.reset();
            return false;
        }
        netIo_ = avio_alloc_context(ioBuffer, kIoBufferSize, 0, netSource_.get(),
                                    netReadCallback, nullptr, netSeekCallback);
        if (!netIo_) {
            av_free(ioBuffer);
            netSource_.reset();
            err_ = "无法创建网络 IO 上下文";
            if (err)
                *err = err_;
            return false;
        }
        customIo_ = true;
        fmt_ = avformat_alloc_context();
        if (!fmt_) {
            err_ = "内存不足（解封装上下文）";
            if (err)
                *err = err_;
            close();
            return false;
        }
        fmt_->pb = netIo_;
        fmt_->flags |= AVFMT_FLAG_CUSTOM_IO;
        rc = avformat_open_input(&fmt_, nullptr, nullptr, nullptr);
    } else {
        rc = avformat_open_input(&fmt_, url.c_str(), nullptr, nullptr);
    }
    if (rc < 0) {
        err_ = "无法打开媒体：" + ffmpeg::avErrorString(rc);
        if (err)
            *err = err_;
        close();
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
        } else if (par->codec_type == AVMEDIA_TYPE_SUBTITLE) {
            SubtitleStreamInfo s;
            s.index = int(i);
            s.codec = avcodec_get_name(par->codec_id);
            s.bitmap = par->codec_id == AV_CODEC_ID_HDMV_PGS_SUBTITLE
                       || par->codec_id == AV_CODEC_ID_DVD_SUBTITLE
                       || par->codec_id == AV_CODEC_ID_DVB_SUBTITLE
                       || par->codec_id == AV_CODEC_ID_XSUB;
            const AVDictionaryEntry* lang = av_dict_get(st->metadata, "language", nullptr, 0);
            if (lang && lang->value)
                s.language = lang->value;
            const AVDictionaryEntry* title = av_dict_get(st->metadata, "title", nullptr, 0);
            if (title && title->value)
                s.title = title->value;
            const AVDictionaryEntry* forced = av_dict_get(st->metadata, "forced", nullptr, 0);
            s.forced = forced && forced->value
                       && (forced->value[0] == '1' || forced->value[0] == 'y'
                           || forced->value[0] == 'Y');
            s.defaultTrack = (st->disposition & AV_DISPOSITION_DEFAULT) != 0;
            info_.subtitle.push_back(s);
            // 默认字幕：优先「默认标记」，否则第一条非位图轨道。
            if (info_.defaultSubtitle < 0
                && (s.defaultTrack || (!s.bitmap && !s.forced)))
                info_.defaultSubtitle = int(info_.subtitle.size()) - 1;
        }
    }

    eof_ = false;
    selectStreams(info_.defaultVideo, info_.defaultAudio, info_.defaultSubtitle);
    return true;
}

void FfmpegDemuxer::selectStreams(int videoIndex, int audioIndex, int subtitleIndex)
{
    selectedVideo_ = -1;
    selectedAudio_ = -1;
    selectedSubtitle_ = -1;

    if (videoIndex >= 0 && videoIndex < int(info_.video.size()))
        selectedVideo_ = info_.video[size_t(videoIndex)].index;
    if (audioIndex >= 0 && audioIndex < int(info_.audio.size()))
        selectedAudio_ = info_.audio[size_t(audioIndex)].index;
    if (subtitleIndex >= 0 && subtitleIndex < int(info_.subtitle.size()))
        selectedSubtitle_ = info_.subtitle[size_t(subtitleIndex)].index;

    videoStreamIndex_ = selectedVideo_;
    audioStreamIndex_ = selectedAudio_;
}

void FfmpegDemuxer::selectSubtitleStream(int streamIndex)
{
    if (streamIndex < 0) {
        selectedSubtitle_ = -1;
        return;
    }
    for (const SubtitleStreamInfo& s : info_.subtitle) {
        if (s.index == streamIndex) {
            selectedSubtitle_ = streamIndex;
            return;
        }
    }
    selectedSubtitle_ = -1;
}

bool FfmpegDemuxer::readAttachments(std::vector<MediaAttachment>* out)
{
    if (!fmt_ || !out)
        return false;

    // 附件（mkv 的内嵌字体）由解封装器直接放在 codecpar->extradata 里，
    // 不作为数据包出现在 av_read_frame —— 这里按流遍历即可，不需要读码流。
    for (unsigned i = 0; i < fmt_->nb_streams; i++) {
        AVStream* st = fmt_->streams[i];
        const AVCodecParameters* par = st->codecpar;
        if (par->codec_type != AVMEDIA_TYPE_ATTACHMENT)
            continue;
        if (!par->extradata || par->extradata_size <= 0)
            continue;
        if (par->codec_id != AV_CODEC_ID_TTF && par->codec_id != AV_CODEC_ID_OTF
            && par->codec_id != AV_CODEC_ID_NONE)
            continue;

        MediaAttachment att;
        const AVDictionaryEntry* name = av_dict_get(st->metadata, "filename", nullptr, 0);
        if (!name)
            name = av_dict_get(st->metadata, "title", nullptr, 0);
        att.name = name && name->value ? name->value : "embedded-font";
        const AVDictionaryEntry* mime = av_dict_get(st->metadata, "mimetype", nullptr, 0);
        if (mime && mime->value)
            att.mimeType = mime->value;
        att.data.assign(par->extradata, par->extradata + par->extradata_size);
        out->push_back(std::move(att));
    }
    return true;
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
        if (idx != selectedVideo_ && idx != selectedAudio_ && idx != selectedSubtitle_) {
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

    const int streamIndex = selectedVideo_ >= 0   ? selectedVideo_
                            : selectedAudio_ >= 0 ? selectedAudio_
                                                  : selectedSubtitle_;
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
    if (netIo_) {
        if (netIo_->buffer)
            av_freep(&netIo_->buffer);
        avio_context_free(&netIo_);
        netIo_ = nullptr;
    }
    netSource_.reset();
    customIo_ = false;
    info_ = MediaInfo{};
    eof_ = false;
    selectedVideo_ = selectedAudio_ = selectedSubtitle_ = -1;
    videoStreamIndex_ = audioStreamIndex_ = -1;
}

AVStream* FfmpegDemuxer::streamAt(int index) const
{
    if (!fmt_ || index < 0 || index >= int(fmt_->nb_streams))
        return nullptr;
    return fmt_->streams[index];
}

AVStream* FfmpegDemuxer::videoStream() const
{
    return streamAt(selectedVideo_);
}

AVStream* FfmpegDemuxer::audioStream() const
{
    return streamAt(selectedAudio_);
}

AVStream* FfmpegDemuxer::subtitleStream() const
{
    return streamAt(selectedSubtitle_);
}

} // namespace cpap::pipeline

