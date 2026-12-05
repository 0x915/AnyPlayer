// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/subtitle/system_fonts.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <system_error>

namespace cpap::pipeline {

namespace {

bool isFontFile(const std::string& name)
{
    auto dot = name.find_last_of('.');
    if (dot == std::string::npos)
        return false;
    std::string ext = name.substr(dot + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return ext == "ttf" || ext == "otf" || ext == "ttc" || ext == "otc";
}

} // namespace

/// Linux：不依赖 fontconfig，直接扫标准字体目录（发行版差异由列表覆盖）。
std::vector<std::string> platformFontFiles()
{
    std::vector<std::string> dirs = {
        "/usr/share/fonts",
        "/usr/local/share/fonts",
        "/usr/share/fonts/truetype",
        "/system/fonts",
    };
    if (const char* home = std::getenv("HOME")) {
        dirs.push_back(std::string(home) + "/.fonts");
        dirs.push_back(std::string(home) + "/.local/share/fonts");
    }

    std::vector<std::string> out;
    std::error_code ec;
    for (const std::string& dir : dirs) {
        if (!std::filesystem::is_directory(dir, ec))
            continue;
        for (auto it = std::filesystem::recursive_directory_iterator(
                 dir, std::filesystem::directory_options::skip_permission_denied, ec);
             it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (ec)
                break;
            const auto& path = it->path();
            if (!it->is_regular_file(ec))
                continue;
            if (isFontFile(path.filename().string()))
                out.push_back(path.string());
            if (out.size() >= 1024)
                break;
        }
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

} // namespace cpap::pipeline
