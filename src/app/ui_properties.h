// SPDX-License-Identifier: LGPL-2.1-or-later
// QML 侧的 UI 数值属性集合（app.ui）：
// 每个成员都是 UiValue<T> 实例（模板），共享同一个缩放系数；
// 读取返回已换算的逻辑值，写入反算成 1x 立即落盘。
#pragma once

#include "ui_property.h"

#include <QObject>
#include <QPointer>

#include <memory>

class QWindow;

namespace cpap {

class SettingsStore;

namespace ui {

class UiProperties : public QObject {
    Q_OBJECT

    /// 生效缩放（共享系数）：覆盖值 > 窗口 DPR > 1
    Q_PROPERTY(qreal scale READ scale NOTIFY scaleChanged)
    Q_PROPERTY(cpap::ui::UiValueBase* sidePanelWidth READ sidePanelWidth CONSTANT)
    Q_PROPERTY(cpap::ui::UiValueBase* leftPanelWidth READ leftPanelWidth CONSTANT)
    Q_PROPERTY(cpap::ui::UiValueBase* windowPosition READ windowPosition CONSTANT)
    Q_PROPERTY(cpap::ui::UiValueBase* windowSize READ windowSize CONSTANT)
    Q_PROPERTY(cpap::ui::UiValueBase* cornerRadius READ cornerRadius CONSTANT)
    /// 全 UI 统一的圆角半径（逻辑像素，不随缩放变化；圆角/直角切换时统一变 0）
    Q_PROPERTY(int radius READ radius NOTIFY radiusChanged)
    /// 主窗体是否圆角；为 false 时 radius 返回 0，所有用它的组件一并变直角
    Q_PROPERTY(bool rounded READ rounded WRITE setRounded NOTIFY roundedChanged)

public:
    explicit UiProperties(SettingsStore* store, QObject* parent = nullptr);

    qreal scale() const;

    UiValueBase* sidePanelWidth() const { return sidePanelWidth_.get(); }
    UiValueBase* leftPanelWidth() const { return leftPanelWidth_.get(); }
    UiValueBase* windowPosition() const { return windowPosition_.get(); }
    UiValueBase* windowSize() const { return windowSize_.get(); }
    UiValueBase* cornerRadius() const { return cornerRadius_.get(); }

    /// 全 UI 统一圆角：圆角模式返回设定半径，直角模式返回 0
    int radius() const { return rounded_ ? cornerRadius_->typed() : 0; }
    bool rounded() const { return rounded_; }
    void setRounded(bool value);

    /// 线条宽度：physicalAt100 为 100% 缩放下的物理像素数，返回当前逻辑宽度
    Q_INVOKABLE qreal stroke(int physicalAt100) const;

    /// 迁移用：把老配置里的窗口尺寸/位置写进 Vec2 属性（内部立即落盘）
    Q_INVOKABLE void seedWindowSize(qreal width, qreal height);
    Q_INVOKABLE void seedWindowPosition(qreal x, qreal y);

    /// 绑定窗口：跟随该窗口所在屏幕的 DPR
    Q_INVOKABLE void attach(QObject* windowObject);

    /// 覆盖生效缩放（0 = 跟随系统），验证缩放相关设计用
    void setScaleOverride(qreal value);
    qreal scaleOverride() const { return scaleOverride_; }

signals:
    void scaleChanged();
    void radiusChanged();
    void roundedChanged();

private:
    void refreshScale();
    void watchScreen();

    PersistenceManager storage_;
    ScaleFactorPtr factor_;
    std::unique_ptr<UiValue<int>> sidePanelWidth_;
    std::unique_ptr<UiValue<int>> leftPanelWidth_;
    std::unique_ptr<UiValue<QPoint>> windowPosition_;
    std::unique_ptr<UiValue<QSize>> windowSize_;
    /// 圆角半径：不随缩放变化（8dp 就是 8dp），所以传空缩放指针
    std::unique_ptr<UiValue<int>> cornerRadius_;
    std::unique_ptr<UiValue<bool>> roundedSetting_;
    bool rounded_ = true;
    QPointer<QWindow> window_;
    QMetaObject::Connection screenConnection_;
    qreal scaleOverride_ = 0.0;
};

} // namespace ui
} // namespace cpap
