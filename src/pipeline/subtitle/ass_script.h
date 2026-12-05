// SPDX-License-Identifier: LGPL-2.1-or-later
//
// ASS 脚本生成：把「明文样式」翻译成一份 V4+ 脚本头部 / 整份脚本。
//
// 明文轨道（SRT / mov_text / WebVTT / 纯文本）并不存在自带样式，
// 这里生成的头部就定义了它的全部外观；ASS/SSA 轨道不会经过这里，
// 因此脚本里的样式、动画、特效一律原样保留。
#pragma once

#include <string>
#include <vector>

#include "cpap/pipeline/subtitle.h"

namespace cpap::pipeline {

/// V4+ 脚本头部（Script Info + 唯一的 Default 样式 + Events 格式行）。
std::string buildAssHeader(const SubtitleStyle& style);

/// 整份脚本：头部 + 所有事件。
std::string buildAssScript(const SubtitleStyle& style,
                           const std::vector<SubtitleEvent>& events);

/// 把一条事件的 chunk 转成 `Dialogue:` 行（chunk 的字段顺序是 Matroska 的）。
std::string assDialogueLine(const SubtitleEvent& event);

/// ASS 颜色：0xAABBGGRR（alpha 是反的）。
std::string assColor(int rgb, int alpha);

} // namespace cpap::pipeline
