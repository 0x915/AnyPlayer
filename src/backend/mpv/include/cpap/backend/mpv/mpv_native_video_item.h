// SPDX-License-Identifier: LGPL-2.1-or-later
// 原生视频子窗口（Windows）：mpv 自建 D3D11 交换链，支持 HDR 直通。
// 子窗口设置 WS_EX_TRANSPARENT，鼠标事件穿透给 Qt 主窗口。
#pragma once

#include <QQuickItem>

namespace cpap {

class MpvPlayer;

class MpvNativeVideoItem : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(QObject* source READ source WRITE setSource NOTIFY sourceChanged)
public:
    explicit MpvNativeVideoItem(QQuickItem* parent = nullptr);
    ~MpvNativeVideoItem() override;

    QObject* source() const { return sourceObject_; }
    void setSource(QObject* source);

signals:
    void sourceChanged();

protected:
    void componentComplete() override;
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
    void ensureWindow();
    void destroyWindow();
    void syncGeometry();

    MpvPlayer* player_ = nullptr;
    QObject* sourceObject_ = nullptr;
    void* hwnd_ = nullptr;
};

} // namespace cpap
