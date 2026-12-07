// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Linux 平台实现。目前只有「桌面窗口外壳 + 回读视频输出」，
// 其余能力沿用基类的安全默认值（不支持）。
#pragma once

#include "../platform.h"

namespace cpap {

class LinuxPlatform final : public Platform {
public:
    PlatformKind kind() const override { return PlatformKind::Linux; }
    const char* name() const override { return "linux"; }

    void registerQmlTypes() override;
    bool hasDesktopWindowChrome() const override { return true; }

    QString hardwareDecoderName() const override { return QStringLiteral("vaapi"); }
    QString hardwareDecoderLabel() const override { return QStringLiteral("VA-API"); }
};

} // namespace cpap
