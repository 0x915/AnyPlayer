// SPDX-License-Identifier: LGPL-2.1-or-later
//
// FFmpeg 解封装实现（IDemuxer）。
#pragma once

#include <memory>
#include <string>

#include "cpap/pipeline/demuxer.h"
#include "cpap/pipeline/net_file.h"

struct AVFormatContext;
struct AVIOContext;
struct AVStream;

namespace cpap::pipeline {

class FfmpegDemuxer final : public IDemuxer {
public:
    FfmpegDemuxer();
    ~FfmpegDemuxer() override;

    FfmpegDemuxer(const FfmpegDemuxer&) = delete;
    FfmpegDemuxer& operator=(const FfmpegDemuxer&) = delete;

    bool open(const std::string& url, std::string* err) override;
    const MediaInfo& info() const override { return info_; }

    bool readPacket(Packet* out) override;
    bool eof() const override { return eof_; }
    bool seek(int64_t ptsMs) override;
    void selectStreams(int videoIndex, int audioIndex, int subtitleIndex = -1) override;
    void selectSubtitleStream(int streamIndex) override;
    bool readAttachments(std::vector<MediaAttachment>* out) override;
    const std::string& lastError() const override { return err_; }
    void close() override;

    /// 解码器需要码流参数来创建 AVCodecContext。
    AVStream* videoStream() const;
    AVStream* audioStream() const;
    AVStream* subtitleStream() const;
    /// 按 AVStream index 取流（字幕解码器用）。
    AVStream* streamAt(int index) const;
    /// 已选字幕流的 AVStream index（-1 = 无）。
    int selectedSubtitleIndex() const { return selectedSubtitle_; }

private:
    AVFormatContext* fmt_ = nullptr;
    /// SMB 等 FFmpeg 原生不支持的协议：自定义 AVIOContext + 读取源。
    AVIOContext* netIo_ = nullptr;
    std::unique_ptr<cpap::net::IFileSource> netSource_;
    bool customIo_ = false;
    MediaInfo info_;
    std::string err_;
    bool eof_ = false;
    int selectedVideo_ = -1;  ///< AVStream::index，而不是 video[] 的下标
    int selectedAudio_ = -1;
    int selectedSubtitle_ = -1;
    int videoStreamIndex_ = -1;
    int audioStreamIndex_ = -1;
};

} // namespace cpap::pipeline

