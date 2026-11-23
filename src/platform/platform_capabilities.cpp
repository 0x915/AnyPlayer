// SPDX-License-Identifier: LGPL-2.1-or-later
#include "platform_capabilities.h"

#if defined(Q_OS_ANDROID)
#include "android_content_uri.h"

#include <unistd.h>
#endif

#include <QtGlobal>

namespace cpap {

bool hasDesktopWindowChrome() {
#if defined(Q_OS_ANDROID)
    return false;
#else
    return true;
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

} // namespace cpap
