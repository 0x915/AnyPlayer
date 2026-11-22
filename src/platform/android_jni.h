// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

namespace cpap {

/// Android: 把进程的 JavaVM 注册给 FFmpeg（av_jni_set_java_vm）。
/// MediaCodec（Surface / native_window）和 audiotrack 都依赖它。
void registerAndroidJvm();

} // namespace cpap
