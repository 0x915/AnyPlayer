// SPDX-License-Identifier: LGPL-2.1-or-later
#include "win_video_output.h"

#include "../readback/readback_video_output.h"

#if defined(CPAP_WITH_NATIVE_PIPELINE)
#include "backend/native/d3d11_video_item.h"
#endif

#include <QMetaObject>
#include <QtQml>

namespace cpap {

QQuickItem* D3d11VideoOutputItem::createOutputItemImpl(bool zeroCopy) {
#if defined(CPAP_WITH_NATIVE_PIPELINE)
    QObject* player = playerObject();
    if (zeroCopy && player) {
        auto* item = new backend::D3d11VideoItem(nullptr);
        // 渲染线程会直接调用播放器：先把对象交给项，再接线。
        item->setPlayer(player);

        // 纹理就绪 → 播放器绑定该纹理作为呈现目标（quintptr 承载 ID3D11Texture2D*）。
        QObject::connect(item, &backend::D3d11VideoItem::textureAttached, item,
                         [player](quintptr texture, int width, int height, bool hdr) {
                             QMetaObject::invokeMethod(player, "attachPresentTarget",
                                                       Q_ARG(quintptr, texture),
                                                       Q_ARG(int, width), Q_ARG(int, height),
                                                       Q_ARG(bool, hdr));
                         });
        QObject::connect(player, SIGNAL(videoFormatKnown(int,int,bool)), item,
                         SLOT(setVideoFormat(int,int,bool)));
        QObject::connect(player, SIGNAL(framePresented()), item, SLOT(markFrameReady()));
        QObject::connect(player, SIGNAL(requestRepaint()), item, SLOT(markFrameReady()));
        QObject::connect(player, SIGNAL(videoFormatKnown(int,int,bool)), this,
                         SLOT(reportVideoFormat(int,int,bool)));

        // 信号可能在本项创建之前就发过了：主动取一次当前格式。
        int width = 0;
        int height = 0;
        if (QMetaObject::invokeMethod(player, "videoWidth", Q_RETURN_ARG(int, width))
            && QMetaObject::invokeMethod(player, "videoHeight", Q_RETURN_ARG(int, height))
            && width > 0 && height > 0) {
            item->setVideoFormat(width, height, false);
            reportVideoFormat(width, height, false);
        }
        return item;
    }
#else
    Q_UNUSED(zeroCopy);
#endif
    // 零拷贝不可用（或未编译 NativePipeline）：走回读。
    return createReadbackOutputItem(this, playerObject());
}

void D3d11VideoOutputItem::applyRenderScale(QQuickItem* item, qreal scale) {
#if defined(CPAP_WITH_NATIVE_PIPELINE)
    if (auto* d3d11 = qobject_cast<backend::D3d11VideoItem*>(item))
        d3d11->setRenderScale(scale);
#else
    Q_UNUSED(item);
    Q_UNUSED(scale);
#endif
}

void registerD3d11VideoOutputItem() {
    qmlRegisterType<D3d11VideoOutputItem>("Cpap", 1, 0, "VideoOutputItem");
}

} // namespace cpap
