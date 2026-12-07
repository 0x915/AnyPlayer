// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Android 平台实现。这是唯一允许出现 JNI / SAF / content:// 的地方之一。
#pragma once

#include "../platform.h"

namespace cpap {

class AndroidPlatform final : public Platform {
public:
    PlatformKind kind() const override { return PlatformKind::Android; }
    const char* name() const override { return "android"; }

    void configureGraphics() override;
    void registerQmlTypes() override;
    void registerRuntime() override;

    bool hasDesktopWindowChrome() const override { return false; }

    PlayableTarget resolvePlayable(const QUrl& url) const override;
    void releasePlayable(int handle) override;

    QString hardwareDecoderName() const override { return QStringLiteral("mediacodec"); }
    QString hardwareDecoderLabel() const override { return QStringLiteral("MediaCodec"); }

    bool openSystemFilePicker() override;
    void setSystemFilePickedHandler(std::function<void(const QString&)> handler) override;
};

} // namespace cpap
