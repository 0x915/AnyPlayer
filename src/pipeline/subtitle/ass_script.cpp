// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/subtitle/ass_script.h"

#include <cstdio>
#include <cstring>
#include <string_view>

namespace cpap::pipeline {

namespace {

/// ASS 的 Style 字段不允许出现逗号；字体名里被判进来的逗号会破坏整行。
std::string sanitize(std::string_view in)
{
    std::string out;
    out.reserve(in.size());
    for (char c : in)
        out.push_back(c == ',' ? ' ' : c);
    return out;
}

std::string formatTime(int64_t ms)
{
    if (ms < 0)
        ms = 0;
    const int64_t cs = ms / 10;   // 百分秒
    const int64_t h = cs / 360000;
    const int64_t m = (cs / 6000) % 60;
    const int64_t s = (cs / 100) % 60;
    const int64_t c = cs % 100;
    char buf[32];
    std::snprintf(buf, sizeof buf, "%lld:%02lld:%02lld.%02lld", static_cast<long long>(h),
                  static_cast<long long>(m), static_cast<long long>(s),
                  static_cast<long long>(c));
    return buf;
}

/// 一条 chunk = "ReadOrder,Layer,Style,Name,MarginL,MarginR,MarginV,Effect,Text"。
/// Text 之后的逗号属于文本，必须原样保留。
std::string chunkFields(const std::string& chunk)
{
    // 去掉 ReadOrder（第一段）：libass 的 Dialogue 行不带它。
    const size_t comma = chunk.find(',');
    return comma == std::string::npos ? chunk : chunk.substr(comma + 1);
}

} // namespace

std::string assColor(int rgb, int alpha)
{
    if (alpha < 0)
        alpha = 0;
    if (alpha > 255)
        alpha = 255;
    char buf[16];
    std::snprintf(buf, sizeof buf, "&H%02X%02X%02X%02X", 255 - alpha, rgb & 0xFF,
                  (rgb >> 8) & 0xFF, (rgb >> 16) & 0xFF);
    return buf;
}

std::string buildAssHeader(const SubtitleStyle& style)
{
    std::string s;
    s.reserve(768);
    s += "[Script Info]\n";
    s += "ScriptType: v4.00+\n";
    s += "Title: cpAnyPlayer text subtitles\n";
    s += "WrapStyle: 0\n";
    s += "ScaledBorderAndShadow: yes\n";
    // 不写 YCbCr Matrix：libass 会按经典 VSFilter 的 BT.601 色彩反算，把纯色（如绿色）
    // 偏成别的色相。我们自己在 GPU 里做色彩管理，不需要这层兼容性抖动。
    // 与 mpv 一致：明文样式以 384x288 为基准，字号 55 相当于常见的三行字幕高度。
    s += "PlayResX: 384\n";
    s += "PlayResY: 288\n";
    s += "\n[V4+ Styles]\n";
    s += "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, "
         "BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, "
         "BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n";

    char line[1024];
    const std::string family =
        style.fontFamily.empty() ? std::string("sans-serif") : sanitize(style.fontFamily);
    std::snprintf(line, sizeof line,
                  "Style: Default,%s,%d,%s,%s,%s,%s,%d,%d,%d,0,%d,%d,%d,0,%d,%d,%d,%d,%d,%d,%d,1\n",
                  family.c_str(), style.fontSize > 0 ? style.fontSize : 55,
                  assColor(style.primaryColor, style.primaryAlpha).c_str(),
                  assColor(style.primaryColor, style.primaryAlpha).c_str(),
                  assColor(style.outlineColor, 255).c_str(),
                  assColor(style.backColor, style.backAlpha).c_str(), style.bold ? -1 : 0,
                  style.italic ? -1 : 0, style.underline ? -1 : 0,
                  style.scaleX > 0 ? style.scaleX : 100, style.scaleY > 0 ? style.scaleY : 100,
                  style.spacing, style.borderStyle > 0 ? style.borderStyle : 1,
                  style.outline, style.shadow, style.alignment > 0 ? style.alignment : 2,
                  style.marginL, style.marginR, style.marginV);
    s += line;
    s += "\n[Events]\n";
    s += "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n";
    return s;
}

std::string assDialogueLine(const SubtitleEvent& event)
{
    std::string s = "Dialogue: 0,";
    s += formatTime(event.startMs);
    s += ',';
    s += formatTime(event.startMs + (event.durationMs > 0 ? event.durationMs : 2000));
    s += ",Default,,";
    s += chunkFields(event.chunk);
    s += '\n';
    return s;
}

std::string buildAssScript(const SubtitleStyle& style,
                           const std::vector<SubtitleEvent>& events)
{
    std::string s = buildAssHeader(style);
    for (const SubtitleEvent& e : events)
        s += assDialogueLine(e);
    return s;
}

} // namespace cpap::pipeline
