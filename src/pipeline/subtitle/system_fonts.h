// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 系统字体来源（平台垫片）。
//
// Windows: libass 内置 DirectWrite 字体提供者，不需要我们枚举 → 返回空列表。
// Android/Linux: libass 没有系统字体提供者（也不带 fontconfig），
//   由这里列出字体文件，交给 AssEngine::addFontFile 注册进 ASS_Library。
//
// 这是唯一允许出现平台路径知识的地方，因此实现放在 src/pipeline/platform/**。
#pragma once

#include <string>
#include <vector>

namespace cpap::pipeline {

/// 系统字体文件绝对路径（去重、按路径排序；找不到返回空）。
std::vector<std::string> platformFontFiles();

} // namespace cpap::pipeline
