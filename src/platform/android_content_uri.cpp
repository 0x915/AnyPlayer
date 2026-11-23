// SPDX-License-Identifier: LGPL-2.1-or-later
#include "android_content_uri.h"

#include <QJniObject>
#include <QtCore/qcoreapplication_platform.h>

namespace cpap {

int openAndroidContentFd(const QString& uri) {
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid()) return -1;

    QJniObject juri = QJniObject::fromString(uri);
    return QJniObject::callStaticMethod<jint>(
        "org/cpap/anyplayer/CpapContentUri", "openFd",
        "(Landroid/content/Context;Ljava/lang/String;)I",
        context.object(), juri.object());
}

} // namespace cpap
