// SPDX-License-Identifier: LGPL-2.1-or-later
// 与缩放相关的本地数据抽象：对外不暴露「存盘的原始值」，
// 只提供已经结合当前缩放换算过的数字（逻辑像素）。
#pragma once

#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QtGlobal>

class QWindow;

namespace cpap {

class SettingsStore;

/// 所有「尺寸」都以 100% 缩放时的像素（= 物理像素）存盘：
///   存 = 逻辑值 × 生效缩放；取 = 存值 ÷ 生效缩放。
/// 调用方（QML）只跟逻辑像素打交道，不接触原始存值。
/// 线条类（边框、分割线）用 strokes()：给 100% 缩放下的物理像素数，返回当前逻辑宽度。
class UiMetrics : public QObject {
    Q_OBJECT
    /// 生效缩放：覆盖值（调试用）> 窗口 DPR > 1
    Q_PROPERTY(qreal scale READ scale NOTIFY scaleChanged)

public:
    explicit UiMetrics(SettingsStore* settings, QObject* parent = nullptr);

    qreal scale() const;

    /// 绑定窗口：用于取该窗口所在屏幕的 DPR
    Q_INVOKABLE void attach(QObject* windowObject);

    /// 覆盖生效缩放（0 = 跟随系统）；用于验证缩放相关的设计
    void setScaleOverride(qreal scale);
    qreal scaleOverride() const { return scaleOverride_; }

    /// 读尺寸（存的是 100% 缩放下的值），返回当前逻辑值；未存过则返回 fallback
    Q_INVOKABLE int length(const QString& key, int fallback) const;
    /// 写尺寸：传当前逻辑值，内部按生效缩放换算成 100% 缩放下的值再存
    Q_INVOKABLE void setLength(const QString& key, int logicalValue);

    /// 线条宽度：physicalAt100 是 100% 缩放下的物理像素数，返回当前逻辑宽度
    /// （保证至少 1 个物理像素，且落在整数物理像素上）
    Q_INVOKABLE qreal strokes(int physicalAt100) const;

    /// 老配置（当时按逻辑像素存）一次性迁移到 100% 标度
    Q_INVOKABLE void migrateLegacyLengths(const QStringList& keys, const QString& markerKey);

signals:
    void scaleChanged();

private:
    void reconnectWindow();

    SettingsStore* settings_ = nullptr;
    QPointer<QWindow> window_;
    QMetaObject::Connection screenConnection_;
    qreal scaleOverride_ = 0.0;
};

} // namespace cpap
