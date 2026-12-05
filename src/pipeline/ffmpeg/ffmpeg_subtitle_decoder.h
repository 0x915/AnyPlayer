// SPDX-License-Identifier: LGPL-2.1-or-later
//
// FFmpeg 字幕解码：把码流里的字幕轨道变成「ASS 头部 + 事件」。
//
// ASS/SSA 轨道：头部取 CodecPrivate，事件取解封装原样内容（Matroska 的
//   "ReadOrder,Layer,Style,Name,MarginL,MarginR,MarginV,Effect,Text"），
//   一行不改地交给 libass，因此脚本里的样式/动画/特效全部保留。
// 明文轨道（subrip/mov_text/webvtt/纯文本）：FFmpeg 已经转成 ASS 文本，
//   头部由我们按用户样式生成，事件补齐到同样的 chunk 格式。
// 位图轨道（PGS/DVD）：暂不支持（bitmap=true 由上层跳过）。
#pragma once

#include <string>
#include <vector>

#include "cpap/pipeline/demuxer.h"
#include "cpap/pipeline/subtitle.h"

struct AVCodecContext;
struct AVSubtitle;

namespace cpap::pipeline {

class FfmpegDemuxer;

class FfmpegSubtitleDecoder {
public:
    FfmpegSubtitleDecoder();
    ~FfmpegSubtitleDecoder();

    FfmpegSubtitleDecoder(const FfmpegSubtitleDecoder&) = delete;
    FfmpegSubtitleDecoder& operator=(const FfmpegSubtitleDecoder&) = delete;

    bool openStream(const FfmpegDemuxer& demuxer, int streamIndex, std::string* err);
    void close();

    int streamIndex() const { return streamIndex_; }
    bool valid() const { return ctx_ != nullptr; }
    bool isAss() const { return ass_; }
    bool isBitmap() const { return bitmap_; }

    /// ASS/SSA 轨道的原始头部（明文轨道为空，由 buildScript 生成）。
    const std::string& header() const { return header_; }

    /// 明文轨道：用给定样式生成整份 ASS 脚本（含已累积的事件）。
    std::string buildScript(const SubtitleStyle& style) const;

    /// 解码一个包；新的事件通过 out 返回（已补齐持续时间）。
    bool decode(const Packet& packet, std::vector<SubtitleEvent>* out);
    /// seek 前调用：把挂起的事件吐出去。
    void flush(std::vector<SubtitleEvent>* out);
    /// seek 后调用：丢弃已累积的事件（脚本内容不变，头部可复用）。
    void clearEvents();

    const std::vector<SubtitleEvent>& events() const { return events_; }

private:
    void collect(AVSubtitle* sub, const Packet& packet, std::vector<SubtitleEvent>* out);
    void emitPending(std::vector<SubtitleEvent>* out);

    AVCodecContext* ctx_ = nullptr;
    int streamIndex_ = -1;
    bool ass_ = false;
    bool bitmap_ = false;
    std::string header_;

    std::vector<SubtitleEvent> events_;   ///< 明文轨道重建样式时要用
    SubtitleEvent pending_;               ///< 等下一个事件来确定持续时间
    bool hasPending_ = false;
    int64_t pendingPts_ = -1;
    unsigned readOrder_ = 0;
    int64_t lastEnd_ = 0;
};

} // namespace cpap::pipeline
