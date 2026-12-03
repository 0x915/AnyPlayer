// SPDX-License-Identifier: LGPL-2.1-or-later
#include "android_file_picker.h"

#include <QCoreApplication>
#include <QDebug>
#include <QJniObject>
#include <QMetaObject>
#include <QtCore/qcoreapplication_platform.h>

#include <jni.h>

#include <functional>

namespace cpap {

namespace {
std::function<void(const QString&)> g_handler;
}

bool openAndroidFilePicker() {
    QJniObject activity = QNativeInterface::QAndroidApplication::context();
    if (!activity.isValid()) return false;

    QJniObject::callStaticMethod<void>(
        "org/cpap/anyplayer/CpapFilePicker", "open", "(Landroid/app/Activity;)V",
        activity.object());
    return true;
}

void setAndroidFilePickedHandler(std::function<void(const QString&)> handler) {
    g_handler = std::move(handler);
}

} // namespace cpap

extern "C" JNIEXPORT void JNICALL
Java_org_cpap_anyplayer_CpapFilePicker_nativeOnFilePicked(JNIEnv* env, jclass,
                                                          jstring juri) {
    if (!juri) return;
    const char* chars = env->GetStringUTFChars(juri, nullptr);
    const QString uri = QString::fromUtf8(chars ? chars : "");
    if (chars) env->ReleaseStringUTFChars(juri, chars);

    QMetaObject::invokeMethod(qApp, [uri] {
        if (cpap::g_handler) cpap::g_handler(uri);
    }, Qt::QueuedConnection);
}
