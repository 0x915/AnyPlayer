// SPDX-License-Identifier: LGPL-2.1-or-later
// 远程控制锁：加锁后吞掉系统人体学输入，只接受 HTTP 注入。
// 长按 ESC 可强制解锁，避免自动化异常时把用户锁在门外。
#pragma once

#include <QEvent>
#include <QObject>
#include <QString>
#include <QTimer>

namespace cpap {

class RemoteControl : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool locked READ locked NOTIFY lockedChanged)
    Q_PROPERTY(QString owner READ owner NOTIFY lockedChanged)
    Q_PROPERTY(qint64 lockedSinceMs READ lockedSinceMs NOTIFY lockedChanged)
    Q_PROPERTY(int leaseMs READ leaseMs NOTIFY lockedChanged)
    Q_PROPERTY(int forceUnlockHoldMs READ forceUnlockHoldMs CONSTANT)

public:
    explicit RemoteControl(QObject* parent = nullptr);

    bool locked() const { return locked_; }
    QString owner() const { return owner_; }
    qint64 lockedSinceMs() const { return lockedSinceMs_; }
    int leaseMs() const { return leaseMs_; }
    int forceUnlockHoldMs() const { return kForceUnlockHoldMs; }
    quint64 swallowedCount() const { return swallowedCount_; }
    int lastBlockedType() const { return lastBlockedType_; }

    /// 获取/续租锁。owner 非空时，其他 owner 不能抢占。
    bool acquire(const QString& owner, int leaseMs, QString* error = nullptr);
    /// 释放锁。owner 非空时必须匹配。
    bool release(const QString& owner, QString* error = nullptr);
    /// 强制解锁（ESC 长按或管理接口）。
    void forceUnlock();
    /// 续租；0 表示不自动过期。
    void renew(int leaseMs);

    static constexpr int kForceUnlockHoldMs = 1500;
    static constexpr int kDefaultLeaseMs = 0;
    /// 首次 HTTP 输入自动加锁时使用的软 owner；显式 owner 可以接管。
    static constexpr const char* kAutoOwner = "http";

signals:
    void lockedChanged();
    void forceUnlocked();
    void leaseExpired();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void setLocked(bool locked, const QString& owner, int leaseMs);
    static bool isHumanInput(QEvent::Type type);

    bool locked_ = false;
    QString owner_;
    qint64 lockedSinceMs_ = 0;
    int leaseMs_ = 0;
    QTimer leaseTimer_;
    QTimer escTimer_;
    bool escDown_ = false;
    bool swallowEscRelease_ = false;
    quint64 swallowedCount_ = 0;
    int lastBlockedType_ = 0;
};

} // namespace cpap
