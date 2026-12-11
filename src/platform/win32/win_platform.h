// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Windows 平台实现。这是唯一允许出现 Win32 / DWM / DXGI 的地方之一。
#pragma once

#include "../platform.h"

namespace cpap {

/// Windows 平台类。继承点：这里可以追加平台独立的方法，
/// 但上层只知道 `Platform`（调用时做好分支屏蔽）。
class WinPlatform final : public Platform {
public:
    PlatformKind kind() const override { return PlatformKind::Windows; }
    const char* name() const override { return "windows"; }

    void configureGraphics() override;
    void installCrashHandler() override;
    void registerQmlTypes() override;

    bool hasDesktopWindowChrome() const override { return true; }
    void applyNativeWindowFrame(QWindow* window) override;
    void applyWindowShape(QWindow* window, bool rounded, int radiusLogical) override;
    void setWindowResizeAspect(QWindow* window, bool enabled, double aspect, int extraWidth,
                               int extraHeight) override;

    bool displayHdrActive() const override;
    double displaySdrWhiteNits() const override;
    double displayPeakNits() const override;

    QString hardwareDecoderName() const override { return QStringLiteral("d3d11va"); }
    QString hardwareDecoderLabel() const override { return QStringLiteral("D3D11VA"); }

    bool supportsVideoZeroCopy() const override { return true; }

    QString normalizeNetworkPath(const QString& path) const override;
};

} // namespace cpap
