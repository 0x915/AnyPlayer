// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/backend/mpv/mpv_native_video_item.h"

#include "cpap/backend/mpv/mpv_player.h"

#include <QQuickWindow>
#include <QDebug>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace cpap {

MpvNativeVideoItem::MpvNativeVideoItem(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents, false);
}

MpvNativeVideoItem::~MpvNativeVideoItem() {
    destroyWindow();
}

void MpvNativeVideoItem::setSource(QObject* source) {
    if (sourceObject_ == source) return;
    sourceObject_ = source;
    player_ = qobject_cast<MpvPlayer*>(source);
    emit sourceChanged();
    ensureWindow();
}

void MpvNativeVideoItem::componentComplete() {
    QQuickItem::componentComplete();
    ensureWindow();
}

void MpvNativeVideoItem::itemChange(ItemChange change, const ItemChangeData& value) {
    QQuickItem::itemChange(change, value);
    switch (change) {
    case ItemSceneChange:
        destroyWindow();
        if (value.window) ensureWindow();
        break;
    case ItemVisibleHasChanged:
#ifdef _WIN32
        if (hwnd_) {
            ShowWindow(reinterpret_cast<HWND>(hwnd_), isVisible() ? SW_SHOWNOACTIVATE : SW_HIDE);
        }
#endif
        break;
    case ItemDevicePixelRatioHasChanged:
        syncGeometry();
        break;
    default:
        break;
    }
}

void MpvNativeVideoItem::ensureWindow() {
#ifdef _WIN32
    if (hwnd_ || !player_ || !window()) return;

    HWND parent = reinterpret_cast<HWND>(window()->winId());
    if (!parent) return;

    hwnd_ = CreateWindowExW(
        WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
        L"STATIC", L"",
        WS_CHILD | WS_VISIBLE | SS_BLACKRECT,
        0, 0, 1, 1,
        parent, nullptr, GetModuleHandleW(nullptr), nullptr);

    if (!hwnd_) {
        qWarning() << "[cpap] CreateWindowEx failed" << GetLastError();
        return;
    }

    player_->initializeNative(reinterpret_cast<quintptr>(hwnd_));
    syncGeometry();
    ShowWindow(reinterpret_cast<HWND>(hwnd_), isVisible() ? SW_SHOWNOACTIVATE : SW_HIDE);
#endif
}

void MpvNativeVideoItem::destroyWindow() {
#ifdef _WIN32
    if (hwnd_) {
        DestroyWindow(reinterpret_cast<HWND>(hwnd_));
        hwnd_ = nullptr;
    }
#endif
}

void MpvNativeVideoItem::syncGeometry() {
#ifdef _WIN32
    if (!hwnd_ || !window()) return;

    const QPointF topLeft = mapToScene(QPointF(0, 0));
    const qreal dpr = window()->effectiveDevicePixelRatio();
    const int x = qRound(topLeft.x() * dpr);
    const int y = qRound(topLeft.y() * dpr);
    const int w = qMax(1, qRound(width() * dpr));
    const int h = qMax(1, qRound(height() * dpr));

    const UINT flags = SWP_NOACTIVATE | (isVisible() ? SWP_SHOWWINDOW : SWP_HIDEWINDOW);
    SetWindowPos(reinterpret_cast<HWND>(hwnd_), HWND_TOP, x, y, w, h, flags);
#endif
}

void MpvNativeVideoItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    syncGeometry();
}

} // namespace cpap

