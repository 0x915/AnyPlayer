// SPDX-License-Identifier: LGPL-2.1-or-later
#include "platform_capabilities.h"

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

} // namespace cpap
