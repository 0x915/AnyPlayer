// SPDX-License-Identifier: LGPL-2.1-or-later
#include "android_video_surface.h"

#include <QDebug>
#include <QJniEnvironment>
#include <QJniObject>
#include <QtCore/qcoreapplication_platform.h>

#include <jni.h>

namespace cpap {

AndroidVideoSurface createAndroidVideoSurface(int timeoutMs) {
    AndroidVideoSurface result;

    QJniObject activity = QNativeInterface::QAndroidApplication::context();
    if (!activity.isValid()) {
        qWarning() << "[cpap] android surface: no activity";
        return result;
    }

    QJniObject::callStaticObjectMethod(
        "org/cpap/anyplayer/CpapVideoSurface", "create",
        "(Landroid/app/Activity;J)Landroid/view/SurfaceView;",
        activity.object(), static_cast<jlong>(timeoutMs));

    QJniObject surface = QJniObject::callStaticObjectMethod(
        "org/cpap/anyplayer/CpapVideoSurface", "surface",
        "()Landroid/view/Surface;");
    if (!surface.isValid()) {
        qWarning() << "[cpap] android surface: timeout waiting for Surface";
        return result;
    }

    QJniEnvironment env;
    result.wid = reinterpret_cast<quintptr>(env->NewGlobalRef(surface.object()));
    result.width = QJniObject::callStaticMethod<jint>(
        "org/cpap/anyplayer/CpapVideoSurface", "width", "()I");
    result.height = QJniObject::callStaticMethod<jint>(
        "org/cpap/anyplayer/CpapVideoSurface", "height", "()I");

    qInfo() << "[cpap] android surface ready" << result.width << "x" << result.height;
    return result;
}

} // namespace cpap
