// SPDX-License-Identifier: LGPL-2.1-or-later
#include "ui_properties.h"

#include "settings_store.h"

#include <QScreen>
#include <QWindow>

#include <cmath>

namespace cpap::ui {

UiProperties::UiProperties(SettingsStore* store, QObject* parent)
    : QObject(parent),
      storage_(store),
      // 所有尺寸属性共享同一个缩放系数（属性本身不存缩放值）
      factor_(std::make_shared<ScaleFactor>(1.0)) {
    connect(factor_.get(), &ScaleFactor::changed, this, &UiProperties::scaleChanged);

    // 侧板栏只有一条（左右由 ui/dockSide 决定），所以只有一份宽度
    sidePanelWidth_ = std::make_unique<UiValue<int>>(storage_, QStringLiteral("ui/sidePanelWidth"),
                                                     320, factor_);
    windowPosition_ = std::make_unique<UiValue<QPoint>>(storage_, QStringLiteral("ui/windowPos"),
                                                        QPoint(0, 0), factor_);
    windowSize_ = std::make_unique<UiValue<QSize>>(storage_, QStringLiteral("ui/windowSize"),
                                                   QSize(1200, 720), factor_);
    // 圆角半径与「圆角/直角」开关都不随缩放变化 → 传空缩放指针（关闭缩放）
    cornerRadius_ = std::make_unique<UiValue<int>>(storage_, QStringLiteral("ui/cornerRadius"),
                                                   8, nullptr);
    roundedSetting_ = std::make_unique<UiValue<bool>>(storage_, QStringLiteral("ui/windowRounded"),
                                                      true, nullptr);

    // UiValue 构造时默认把 Qt 父对象设成 SettingsStore（storage.ownerObject()），
    // 但这里同时用 unique_ptr 持有它们——两份所有权会在析构时双重释放
    // （SettingsStore 先删一次，~UiProperties 再删一次 → 退出时 0xC0000005）。
    // 改挂到本对象：unique_ptr 成员先于 ~QObject 析构，Qt 那边的子对象列表会自动摘除。
    for (UiValueBase* value : {static_cast<UiValueBase*>(sidePanelWidth_.get()),
                               static_cast<UiValueBase*>(windowPosition_.get()),
                               static_cast<UiValueBase*>(windowSize_.get()),
                               static_cast<UiValueBase*>(cornerRadius_.get()),
                               static_cast<UiValueBase*>(roundedSetting_.get())}) {
        value->setParent(this);
    }

    rounded_ = roundedSetting_->typed();
    connect(cornerRadius_.get(), &UiValueBase::valueChanged, this, &UiProperties::radiusChanged);
}

void UiProperties::setRounded(bool value) {
    roundedSetting_->setTyped(value);   // 即改即写
    if (rounded_ == value)
        return;
    rounded_ = value;
    emit roundedChanged();
    emit radiusChanged();
}

qreal UiProperties::scale() const {
    return factor_->value();
}

qreal UiProperties::stroke(int physicalAt100) const {
    const qreal s = scale();
    const qreal dpr = s > 0.0 ? s : 1.0;
    // 100% 缩放下的 n 个物理像素 → 当前缩放下的整数物理像素 → 换算回逻辑像素
    const int physical = qMax(1, int(std::floor(physicalAt100 * dpr)));
    return physical / dpr;
}

void UiProperties::seedWindowSize(qreal width, qreal height) {
    windowSize_->setTyped(QSize(qRound(width), qRound(height)));
}

void UiProperties::seedWindowPosition(qreal x, qreal y) {
    windowPosition_->setTyped(QPoint(qRound(x), qRound(y)));
}

void UiProperties::attach(QObject* windowObject) {
    window_ = qobject_cast<QWindow*>(windowObject);
    watchScreen();
    refreshScale();
}

void UiProperties::setScaleOverride(qreal value) {
    const qreal v = (value > 0.1 && value < 8.0) ? value : 0.0;
    if (qFuzzyCompare(1.0 + scaleOverride_, 1.0 + v))
        return;
    scaleOverride_ = v;
    refreshScale();
}

void UiProperties::refreshScale() {
    qreal value = scaleOverride_;
    if (value <= 0.0) {
        const qreal dpr = window_ ? window_->devicePixelRatio() : 1.0;
        value = dpr > 0.0 ? dpr : 1.0;
    }
    factor_->setValue(value);
}

void UiProperties::watchScreen() {
    if (screenConnection_)
        QObject::disconnect(screenConnection_);
    screenConnection_ = {};
    if (!window_)
        return;
    auto rebind = [this] {
        watchScreen();
        refreshScale();
    };
    screenConnection_ = connect(window_, &QWindow::screenChanged, this, rebind);
    if (QScreen* screen = window_->screen()) {
        // DPR 变化（系统缩放调整）后重新换算逻辑值
        connect(screen, &QScreen::logicalDotsPerInchChanged, this, [this] { refreshScale(); });
        connect(screen, &QScreen::physicalDotsPerInchChanged, this, [this] { refreshScale(); });
    }
}

} // namespace cpap::ui
