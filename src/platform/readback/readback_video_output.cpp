// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 回读路径的视频输出项：所有平台共用（Android / Linux，以及 Windows 在
// 零拷贝不可用时的退化路径）。这里不出现任何平台判断。
#include "../video_output_item.h"
#include "readback_video_output.h"

#include "backend/native/video_texture_item.h"

#include <QImage>
#include <QMetaObject>
#include <QtQml>

namespace cpap {

QQuickItem* createReadbackOutputItem(VideoOutputItem* host, QObject* player) {
#if defined(CPAP_WITH_NATIVE_PIPELINE)
    auto* item = new backend::VideoTextureItem(nullptr);
    if (!player || !host)
        return item;

    QObject::connect(player, SIGNAL(frameReady(QImage)), item, SLOT(setFrame(QImage)));
    QObject::connect(player, SIGNAL(videoFormatKnown(int,int,bool)), host,
                     SLOT(reportVideoFormat(int,int,bool)));

    // 信号可能在项创建之前就发过：主动取一次当前格式。
    int width = 0;
    int height = 0;
    if (QMetaObject::invokeMethod(player, "videoWidth", Q_RETURN_ARG(int, width))
        && QMetaObject::invokeMethod(player, "videoHeight", Q_RETURN_ARG(int, height))
        && width > 0 && height > 0) {
        host->reportVideoFormat(width, height, false);
    }
    return item;
#else
    // 未构建管线（依赖不完整）时没有视频输出：返回空，UI 只显示无画面占位。
    Q_UNUSED(host);
    Q_UNUSED(player);
    return nullptr;
#endif
}

void registerReadbackVideoOutputItem() {
    qmlRegisterType<ReadbackVideoOutputItem>("Cpap", 1, 0, "VideoOutputItem");
}

} // namespace cpap
