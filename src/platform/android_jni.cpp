// SPDX-License-Identifier: LGPL-2.1-or-later
#include "android_jni.h"

#include <QDebug>
#include <QJniEnvironment>
#include <QLibrary>

namespace cpap {

void registerAndroidJvm() {
    JavaVM* vm = QJniEnvironment::javaVM();
    if (!vm) {
        qWarning() << "[cpap] android JNI: no JavaVM";
        return;
    }

    // FFmpeg 把 av_jni_set_java_vm 放在 libavcodec（符号版本 LIBAVCODEC_*）。
    using SetJavaVmFn = int (*)(void*, void*);
    for (const char* name : {"avcodec", "avutil"}) {
        QLibrary lib(QString::fromLatin1(name));
        auto fn = reinterpret_cast<SetJavaVmFn>(lib.resolve("av_jni_set_java_vm"));
        if (fn) {
            const int rc = fn(vm, nullptr);
            qInfo() << "[cpap] android JNI: av_jni_set_java_vm" << rc << "via" << name;
            return;
        }
    }
    qWarning() << "[cpap] android JNI: av_jni_set_java_vm not found";
}

} // namespace cpap
