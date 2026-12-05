// SPDX-License-Identifier: LGPL-2.1-or-later
// 远程虚拟光标：纯视觉模型，不拦截任何输入。
// 鼠标=实心；触摸/笔=空心；触摸长按=空心进度环。
#pragma once

#include "cpap/input/input_event.h"

#include <QObject>
#include <QString>
#include <QTimer>

namespace cpap {

class RemoteCursorModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool visible READ visible NOTIFY changed)
    Q_PROPERTY(qreal x READ x NOTIFY changed)
    Q_PROPERTY(qreal y READ y NOTIFY changed)
    Q_PROPERTY(QString device READ device NOTIFY changed)
    Q_PROPERTY(bool pressed READ pressed NOTIFY changed)
    Q_PROPERTY(qreal longPressProgress READ longPressProgress NOTIFY changed)
    Q_PROPERTY(int tapPulse READ tapPulse NOTIFY tapPulseChanged)

public:
    explicit RemoteCursorModel(QObject* parent = nullptr);

    bool visible() const { return visible_; }
    qreal x() const { return x_; }
    qreal y() const { return y_; }
    QString device() const { return device_; }
    bool pressed() const { return pressed_; }
    qreal longPressProgress() const { return progress_; }
    int tapPulse() const { return tapPulse_; }

    /// 远程注入的归一化事件驱动光标。
    void onInputEvent(const InputEvent& event);
    /// 语义动作的反馈脉冲（如 /v1/action）。
    void pulseAt(qreal x, qreal y, const QString& device = QStringLiteral("mouse"));
    void hide();

signals:
    void changed();
    void tapPulseChanged();

private:
    void setVisible(bool visible);
    void updateProgress();

    bool visible_ = false;
    qreal x_ = 0.0;
    qreal y_ = 0.0;
    QString device_ = QStringLiteral("mouse");
    bool pressed_ = false;
    qreal progress_ = 0.0;
    int tapPulse_ = 0;
    qint64 pressStartMs_ = 0;

    QTimer tickTimer_;
    QTimer hideTimer_;
};

} // namespace cpap
