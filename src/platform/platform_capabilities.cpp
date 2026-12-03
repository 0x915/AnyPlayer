// SPDX-License-Identifier: LGPL-2.1-or-later
#include "platform_capabilities.h"

#if defined(Q_OS_ANDROID)
#include "android_content_uri.h"
#include "android_file_picker.h"

#include <unistd.h>
#endif

#include <QtGlobal>

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#endif

#if defined(Q_OS_WIN)
#pragma comment(lib, "dwmapi.lib")
#endif

#include <QWindow>

namespace cpap {

bool hasDesktopWindowChrome() {
#if defined(Q_OS_ANDROID)
    return false;
#else
    return true;
#endif
}

void applyNativeWindowFrame(QWindow* window) {
#if defined(Q_OS_WIN)
    if (!window) return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd) return;

    // 与系统对话框一致的深色边框 + 圆角（Windows 11）。
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));

    const int corner = 2;   // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));

    // COLORREF: 0x00BBGGRR —— 取主题边框色附近的中性灰
    const COLORREF borderColor = RGB(0x4A, 0x4A, 0x4A);
    DwmSetWindowAttribute(hwnd, 34 /*DWMWA_BORDER_COLOR*/, &borderColor, sizeof(borderColor));
#else
    (void)window;
#endif
}

bool supportsNativeHdrWindow() {
#if defined(Q_OS_WIN)
    return true;
#else
    return false;
#endif
}

QString resolvePlayableUrl(const QUrl& url, int* handle) {
    if (handle) *handle = -1;

#if defined(Q_OS_ANDROID)
    if (url.scheme().compare(QStringLiteral("content"), Qt::CaseInsensitive) == 0) {
        const int fd = openAndroidContentFd(url.toString());
        if (fd < 0) return {};
        if (handle) *handle = fd;
        return QStringLiteral("/proc/self/fd/%1").arg(fd);
    }
#endif

    if (url.isLocalFile()) return url.toLocalFile();
    return url.toString();
}

void closePlayableHandle(int handle) {
#if defined(Q_OS_ANDROID)
    if (handle >= 0) ::close(handle);
#else
    (void)handle;
#endif
}

bool openSystemFilePicker() {
#if defined(Q_OS_ANDROID)
    return openAndroidFilePicker();
#else
    return false;
#endif
}

void setSystemFilePickedHandler(std::function<void(const QString&)> handler) {
#if defined(Q_OS_ANDROID)
    setAndroidFilePickedHandler(std::move(handler));
#else
    (void)handler;
#endif
}

} // namespace cpap
