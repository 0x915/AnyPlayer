// SPDX-License-Identifier: LGPL-2.1-or-later
#include "remote_control.h"

#include "cpap/input/remote_event.h"

#include <QDateTime>
#include <QEvent>
#include <QKeyEvent>

namespace cpap {

RemoteControl::RemoteControl(QObject* parent) : QObject(parent) {
    leaseTimer_.setSingleShot(true);
    QObject::connect(&leaseTimer_, &QTimer::timeout, this, [this] {
        if (!locked_) return;
        emit leaseExpired();
        setLocked(false, QString(), 0);
    });

    escTimer_.setSingleShot(true);
    QObject::connect(&escTimer_, &QTimer::timeout, this, [this] {
        if (locked_ && escDown_)
            forceUnlock();
    });
}

bool RemoteControl::acquire(const QString& owner, int leaseMs, QString* error) {
    const QString effectiveOwner = owner.isEmpty() ? QStringLiteral("anonymous") : owner;
    if (locked_ && !owner_.isEmpty() && owner_ != effectiveOwner
        && owner_ != QLatin1String(kAutoOwner)) {
        if (error) *error = QStringLiteral("远程控制已被 %1 锁定").arg(owner_);
        return false;
    }

    setLocked(true, effectiveOwner, qMax(0, leaseMs));
    return true;
}

bool RemoteControl::release(const QString& owner, QString* error) {
    if (!locked_)
        return true;
    if (!owner.isEmpty() && owner != owner_
        && owner_ != QLatin1String(kAutoOwner)) {
        if (error) *error = QStringLiteral("锁持有者是 %1，不是 %2").arg(owner_, owner);
        return false;
    }
    setLocked(false, QString(), 0);
    return true;
}

void RemoteControl::forceUnlock() {
    if (!locked_) return;
    setLocked(false, QString(), 0);
    // 吞掉可能还在路上的 ESC release，避免解锁后触发 UiBack。
    swallowEscRelease_ = true;
    emit forceUnlocked();
}

void RemoteControl::renew(int leaseMs) {
    if (!locked_) return;
    leaseMs_ = qMax(0, leaseMs);
    if (leaseMs_ > 0)
        leaseTimer_.start(leaseMs_);
    else
        leaseTimer_.stop();
    emit lockedChanged();
}

void RemoteControl::setLocked(bool locked, const QString& owner, int leaseMs) {
    const bool changed = locked_ != locked
        || owner_ != owner
        || leaseMs_ != leaseMs;
    locked_ = locked;
    owner_ = locked ? owner : QString();
    leaseMs_ = locked ? leaseMs : 0;
    lockedSinceMs_ = locked ? QDateTime::currentMSecsSinceEpoch() : 0;

    if (locked_ && leaseMs_ > 0)
        leaseTimer_.start(leaseMs_);
    else
        leaseTimer_.stop();

    if (!locked_) {
        if (escDown_)
            swallowEscRelease_ = true;
        escDown_ = false;
        escTimer_.stop();
    }

    if (changed)
        emit lockedChanged();
}

bool RemoteControl::isHumanInput(QEvent::Type type) {
    switch (type) {
    case QEvent::KeyPress:
    case QEvent::KeyRelease:
    case QEvent::ShortcutOverride:
    case QEvent::Shortcut:
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseMove:
    case QEvent::Wheel:
    case QEvent::HoverEnter:
    case QEvent::HoverMove:
    case QEvent::HoverLeave:
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd:
    case QEvent::TouchCancel:
    case QEvent::TabletPress:
    case QEvent::TabletRelease:
    case QEvent::TabletMove:
    case QEvent::NativeGesture:
    case QEvent::Gesture:
    case QEvent::GestureOverride:
    case QEvent::InputMethod:
    case QEvent::ContextMenu:
    case QEvent::DragEnter:
    case QEvent::DragMove:
    case QEvent::DragLeave:
    case QEvent::Drop:
        return true;
    default:
        return false;
    }
}

bool RemoteControl::eventFilter(QObject* watched, QEvent* event) {
    Q_UNUSED(watched);

    // 远程注入通过线程内作用域标记；加锁时也必须放行。
    if (remoteEventScope().active)
        return false;

    if (!locked_) {
        if (swallowEscRelease_ && event->type() == QEvent::KeyRelease) {
            auto* key = static_cast<QKeyEvent*>(event);
            if (key->key() == Qt::Key_Escape) {
                swallowEscRelease_ = false;
                return true;
            }
        }
        return false;
    }

    if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) {
        ++swallowedCount_;
        lastBlockedType_ = static_cast<int>(event->type());
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) {
            if (event->type() == QEvent::KeyPress) {
                if (!key->isAutoRepeat()) {
                    escDown_ = true;
                    escTimer_.start(kForceUnlockHoldMs);
                }
            } else {
                escDown_ = false;
                escTimer_.stop();
            }
            return true;
        }
        return true;
    }

    if (isHumanInput(event->type())) {
        ++swallowedCount_;
        lastBlockedType_ = static_cast<int>(event->type());
        return true;
    }
    return false;
}

} // namespace cpap
