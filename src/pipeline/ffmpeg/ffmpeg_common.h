// SPDX-License-Identifier: LGPL-2.1-or-later
//
// FFmpeg 实现内部的公共工具：错误串、颜色元数据、AVFrame → DecodedFrame。
// 只在 src/pipeline/ffmpeg/** 内使用；契约层看不到这些类型。
#pragma once

#include <string>

#include "cpap/pipeline/video_frame.h"

struct AVFrame;
struct AVCodecParameters;
struct AVStream;

namespace cpap::pipeline::ffmpeg {

std::string avErrorString(int err);

/// 从码流参数（AVCodecParameters / AVStream）提取静态颜色信息与 HDR 元数据。
ColorInfo colorInfoFromCodecParameters(const AVCodecParameters* par);
void mergeHdrMetadataFromCodecParameters(const AVCodecParameters* par, ColorInfo* color);

/// 解码帧自带的颜色信息优先于码流参数（部分文件只在帧上标注）。
ColorInfo colorInfoFromFrame(const AVFrame* frame);

/// 把 AVFrame 的平面布局翻译成契约层的 PlaneInfo。
/// 只支持非位流/非调色板的像素格式；返回 false 时调用方需要走 swscale 兜底。
bool fillPlanesFromFrame(const AVFrame* frame, DecodedFrame* out);

/// 填充 DecodedFrame 的通用字段（尺寸/位深/时间戳/平面）。
/// owned 的所有权转移给 out->keepAlive，平面指针指向它。
void fillDecodedFrame(AVFrame* owned, int64_t ptsMs, int64_t durationMs, DecodedFrame* out);

} // namespace cpap::pipeline::ffmpeg
