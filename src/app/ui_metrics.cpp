// SPDX-License-Identifier: LGPL-2.1-or-later
#include "ui_metrics.h"

#include "settings_store.h"

#include <QScreen>
#include <QWindow>

#include <cmath>

namespace cpap {

UiMetrics::UiMetrics(SettingsStore* settings, QObject* parent)
    : QObject(parent), settings_(settings) {}

qreal UiMetrics::scale() const {
    if (scaleOverride_ > 0.0)
        return scaleOverride_;
    if (window_) {
        const qreal dpr = window_->devicePixelRatio();
        if (dpr > 0.0)
            return dpr;
    }
    return 1.0;
}

void UiMetrics::attach(QObject* windowObject) {
    window_ = qobject_cast<QWindow*>(windowObject);
    reconnectWindow();
    emit scaleChanged();
}

void UiMetrics::setScaleOverride(qreal scale) {
    const qreal value = (scale > 0.1 && scale < 8.0) ? scale : 0.0;
    if (qFuzzyCompare(1.0 + scaleOverride_, 1.0 + value))
        return;
    scaleOverride_ = value;
    emit scaleChanged();
}

int UiMetrics::length(const QString& key, int fallback) const {
    if (!settings_ || !settings_->contains(key))
        return fallback;
    const qreal stored = settings_->get(key, fallback).toDouble();
    const qreal s = scale();
    return qRound(stored / (s > 0.0 ? s : 1.0));
}

void UiMetrics::setLength(const QString& key, int logicalValue) {
    if (!settings_)
        return;
    const qreal s = scale();
    settings_->set(key, qRound(logicalValue * (s > 0.0 ? s : 1.0)));
}

qreal UiMetrics::strokes(int physicalAt100) const {
    const qreal s = scale();
    const qreal dpr = s > 0.0 ? s : 1.0;
    // 100% 缩放下 n 个物理像素 → 当前缩放下的物理像素数（向下取整到整数物理像素）
    const int physical = qMax(1, int(std::floor(physicalAt100 * dpr)));
    return physical / dpr;
}

void UiMetrics::migrateLegacyLengths(const QStringList& keys, const QString& markerKey) {
    if (!settings_)
        return;
    if (settings_->get(markerKey, 0).toInt() >= 1)
        return;
    const qreal s = scale();
    const qreal dpr = s > 0.0 ? s : 1.0;
    for (const QString& key : keys) {
        if (settings_->contains(key))
            settings_->set(key, qRound(settings_->get(key, 0).toDouble() * dpr));
    }
    settings_->set(markerKey, 1);
}

void UiMetrics::reconnectWindow() {
    if (screenConnection_)
        QObject::disconnect(screenConnection_);
    screenConnection_ = {};
    if (!window_)
        return;
    auto onScreenChanged = [this]() {
        reconnectWindow();
        emit scaleChanged();
    };
    screenConnection_ = connect(window_, &QWindow::screenChanged, this, onScreenChanged);
}

} // namespace cpap
