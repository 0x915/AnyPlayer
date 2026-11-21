// SPDX-License-Identifier: LGPL-2.1-or-later
// 轻量设置存储：QSettings 后端，供 QML 读写。
#pragma once

#include <QObject>
#include <QSettings>
#include <QVariant>

namespace cpap {

class SettingsStore : public QObject {
    Q_OBJECT
public:
    explicit SettingsStore(QObject* parent = nullptr);

    Q_INVOKABLE QVariant get(const QString& key, const QVariant& fallback = {}) const;
    Q_INVOKABLE void set(const QString& key, const QVariant& value);
    Q_INVOKABLE bool contains(const QString& key) const;
    Q_INVOKABLE void sync();

signals:
    void changed(const QString& key, const QVariant& value);

private:
    QSettings settings_;
};

} // namespace cpap
