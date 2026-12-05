// SPDX-License-Identifier: LGPL-2.1-or-later
#include "remote_cursor.h"

#include <QDateTime>

#include <algorithm>

namespace cpap {

namespace {

QString deviceName(DeviceClass device) {
    switch (device) {
    case DeviceClass::Touch: return QStringLiteral("touch");
    case DeviceClass::Pen: return QStringLiteral("pen");
    case DeviceClass::Mouse: return QStringLiteral("mouse");
    default: return QStringLiteral("mouse");
    }
}

constexpr int kHideMs = 1200;
constexpr int kPulseHideMs = 500;
constexpr int kTickMs = 33;
constexpr qreal kLongPressMs = 500.0;

} // namespace

RemoteCursorModel::RemoteCursorModel(QObject* parent) : QObject(parent) {
    tickTimer_.setInterval(kTickMs);
    QObject::connect(&tickTimer_, &QTimer::timeout, this, [this] {
        updateProgress();
    });

    hideTimer_.setSingleShot(true);
    QObject::connect(&hideTimer_, &QTimer::timeout, this, [this] {
        hide();
    });
}

void RemoteCursorModel::onInputEvent(const InputEvent& event) {
    x_ = event.x;
    y_ = event.y;
    device_ = deviceName(event.device);

    if (event.phase == InputPhase::Press) {
        pressed_ = true;
        progress_ = 0.0;
        pressStartMs_ = static_cast<qint64>(event.timeMs);
        if (pressStartMs_ <= 0)
            pressStartMs_ = QDateTime::currentMSecsSinceEpoch();
        if (event.device == DeviceClass::Touch || event.device == DeviceClass::Pen)
            tickTimer_.start();
        hideTimer_.stop();
    } else if (event.phase == InputPhase::Release) {
        const bool wasLongPress = progress_ >= 0.99;
        pressed_ = false;
        progress_ = 0.0;
        tickTimer_.stop();
        if (!wasLongPress) {
            ++tapPulse_;
            emit tapPulseChanged();
        }
        hideTimer_.start(kHideMs);
    } else if (event.phase == InputPhase::Cancel) {
        pressed_ = false;
        progress_ = 0.0;
        tickTimer_.stop();
        hideTimer_.start(kHideMs);
    } else {
        hideTimer_.start(kHideMs);
    }

    if (!visible_)
        setVisible(true);
    emit changed();
}

void RemoteCursorModel::pulseAt(qreal x, qreal y, const QString& device) {
    x_ = x;
    y_ = y;
    device_ = device;
    pressed_ = false;
    progress_ = 0.0;
    ++tapPulse_;
    if (!visible_)
        setVisible(true);
    emit tapPulseChanged();
    emit changed();
    hideTimer_.start(kPulseHideMs);
}

void RemoteCursorModel::hide() {
    if (!visible_)
        return;
    pressed_ = false;
    progress_ = 0.0;
    tickTimer_.stop();
    setVisible(false);
    emit changed();
}

void RemoteCursorModel::setVisible(bool visible) {
    visible_ = visible;
}

void RemoteCursorModel::updateProgress() {
    if (!pressed_)
        return;
    const qreal elapsed = static_cast<qreal>(
        QDateTime::currentMSecsSinceEpoch() - pressStartMs_);
    const qreal next = std::clamp(elapsed / kLongPressMs, 0.0, 1.0);
    if (next == progress_)
        return;
    progress_ = next;
    emit changed();
    if (progress_ >= 1.0)
        tickTimer_.stop();
}

} // namespace cpap
