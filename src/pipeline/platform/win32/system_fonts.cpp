// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/subtitle/system_fonts.h"

namespace cpap::pipeline {

// Windows: libass 编进了 DirectWrite 字体提供者，能直接枚举系统字体；
// 自己再扫一遍 C:\Windows\Fonts 只会重复注册、拖慢打开速度。
std::vector<std::string> platformFontFiles()
{
    return {};
}

} // namespace cpap::pipeline
