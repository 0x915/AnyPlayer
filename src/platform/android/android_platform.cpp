// SPDX-License-Identifier: LGPL-2.1-or-later
#include "android_platform.h"

#include "../android_content_uri.h"
#include "../android_file_picker.h"
#include "../android_jni.h"
#include "../readback/readback_video_output.h"

#include <QQuickWindow>

#include <unistd.h>

namespace cpap {

void AndroidPlatform::configureGraphics() {
    // 原生视频平面：Qt 表面需要 alpha，才能让下方的视频透出来。
    QQuickWindow::setDefaultAlphaBuffer(true);
}

void AndroidPlatform::registerQmlTypes() {
    // 目前没有 GPU 零拷贝（AHardwareBuffer 垫片待真机验证）：统一走回读。
    registerReadbackVideoOutputItem();
}

void AndroidPlatform::registerRuntime() {
    // FFmpeg（MediaCodec / audiotrack）需要进程的 JavaVM。
    registerAndroidJvm();
}

PlayableTarget AndroidPlatform::resolvePlayable(const QUrl& url) const {
    PlayableTarget target;
    if (url.scheme().compare(QStringLiteral("content"), Qt::CaseInsensitive) == 0) {
        const int fd = openAndroidContentFd(url.toString());
        if (fd < 0)
            return target;   // path 为空 = 不可读
        target.handle = fd;
        target.path = QStringLiteral("/proc/self/fd/%1").arg(fd);
        return target;
    }
    return Platform::resolvePlayable(url);
}

void AndroidPlatform::releasePlayable(int handle) {
    if (handle >= 0)
        ::close(handle);
}

bool AndroidPlatform::openSystemFilePicker() {
    return openAndroidFilePicker();
}

void AndroidPlatform::setSystemFilePickedHandler(std::function<void(const QString&)> handler) {
    setAndroidFilePickedHandler(std::move(handler));
}

std::unique_ptr<Platform> createPlatform() {
    return std::make_unique<AndroidPlatform>();
}

} // namespace cpap
