// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 管线契约 · 字幕
//
// 这一层只描述「字幕是什么」，不出现 libass / FFmpeg 类型：
//   · 轨道描述（来自解封装）
//   · 明文样式的可调项（用于把 SRT/纯文本转成 ASS，再交给同一个渲染器）
//   · 渲染结果的位图（RGBA8，坐标已换算到显示像素）
//
// 设计要点（对齐 doc/17 §6.5）：
//   ASS/SSA 的样式、动画、特效、定位全部由 libass 解释，我们不解析脚本；
//   明文轨道由我们生成一份带用户样式的 ASS 头，再走同一条渲染路径，
//   因此「调字体」不会带来第二套渲染代码。
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cpap::pipeline {

/// 媒体里的字幕轨道（下标与 demuxer 的 MediaInfo::subtitle 一致）。
struct SubtitleStreamInfo {
    int index = -1;           ///< AVStream index（后端的 track id 就用它）
    std::string codec;        ///< "ass" / "subrip" / "hdmv_pgs_subtitle" ...
    std::string language;
    std::string title;
    bool bitmap = false;      ///< PGS / DVD 位图字幕：不经 libass
    bool forced = false;
    bool defaultTrack = false;
};

/// 明文（SRT / mov_text / 纯文本）字幕的外观。
/// ASS/SSA 轨道完全按脚本自身样式渲染，这里的值只用于脚本没有的信息（缺字体时兜底）。
struct SubtitleStyle {
    std::string fontFamily = "sans-serif";
    int fontSize = 55;               ///< 以 384x288 的 PlayRes 为基准（与 mpv 的 sub-font-size 同量级）
    /// RGB（0xRRGGBB）
    int primaryColor = 0xFFFFFF;
    int outlineColor = 0x000000;
    int backColor = 0x000000;
    int outline = 2;                 ///< 描边宽度（相对字号）
    int shadow = 0;                  ///< 阴影距离
    bool bold = false;
    bool italic = false;
    bool underline = false;
    int borderStyle = 1;             ///< 1=描边+阴影，3=不透明底框
    int alignment = 2;               ///< 小键盘布局：2=底部居中，8=顶部居中
    int marginL = 10;
    int marginR = 10;
    int marginV = 10;
    int scaleX = 100;                ///< 百分比
    int scaleY = 100;
    int spacing = 0;
    int primaryAlpha = 255;          ///< 0..255（255 = 完全不透明）
    int backAlpha = 128;

    bool operator==(const SubtitleStyle&) const = default;
};

/// 一帧字幕位图：RGBA8 非预乘，sRGB。坐标是显示像素（已经算好位置）。
/// 只覆盖字幕实际占据的矩形，避免每帧上传整屏。
struct SubtitleBitmap {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;

    bool empty() const { return width <= 0 || height <= 0 || pixels.empty(); }
    void clear()
    {
        x = y = width = height = 0;
        pixels.clear();
    }
};

/// 字幕渲染器的输入：ASS 脚本文本（外部 .ass/.ssa 文件整份读入）。
struct SubtitleScript {
    std::string text;
    std::string name;   ///< 用于日志与码页猜测（"file.ass"）
};

/// 一条字幕事件（Matroska 的 ASS 包格式）：
/// "ReadOrder,Layer,Style,Name,MarginL,MarginR,MarginV,Effect,Text"
/// ASS/SSA 轨道直接透出解封装的内容；明文轨道由我们按用户样式生成。
struct SubtitleEvent {
    int64_t startMs = 0;
    int64_t durationMs = 0;
    std::string chunk;
};

} // namespace cpap::pipeline
