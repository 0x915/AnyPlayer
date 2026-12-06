// SPDX-License-Identifier: LGPL-2.1-or-later
// 轻量设置存储：绑定一个持久化配置文件（INI），供 QML 与 UI 数值属性读写。
#pragma once

#include <QObject>
#include <QSettings>
#include <QString>
#include <QVariant>

namespace cpap {

class SettingsStore : public QObject {
    Q_OBJECT
public:
    explicit SettingsStore(const QString& filePath, QObject* parent = nullptr);

    Q_INVOKABLE QVariant get(const QString& key, const QVariant& fallback = {}) const;
    Q_INVOKABLE void set(const QString& key, const QVariant& value);
    Q_INVOKABLE bool contains(const QString& key) const;
    Q_INVOKABLE void sync();

    /// 绑定的配置文件路径
    QString filePath() const { return filePath_; }

    /// 老版本把配置存在注册表里：首次使用新配置文件时整体迁移一次。
    void migrateFromLegacyStore();

signals:
    void changed(const QString& key, const QVariant& value);

private:
    QString filePath_;
    QSettings settings_;
};

} // namespace cpap
