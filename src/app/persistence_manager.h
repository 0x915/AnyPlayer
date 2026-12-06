// SPDX-License-Identifier: LGPL-2.1-or-later
// 持久化配置文件的管理对象：一个实例绑定一个配置文件（SettingsStore），
// UI 数值属性都挂在它上面，**写入立即落盘**（不等到程序退出，避免崩溃丢配置）。
#pragma once

#include <QString>
#include <QVariant>

namespace cpap {

class SettingsStore;

namespace ui {

class PersistenceManager {
public:
    /// store 已绑定具体配置文件；一个 PersistenceManager 对应一份配置
    explicit PersistenceManager(SettingsStore* store);

    QString filePath() const;
    /// 底层 QObject（用来给派生对象做 parent）
    QObject* ownerObject() const;

    /// 原始值（存的就是 100% 缩放时的数值，不做任何换算）
    QVariant raw(const QString& key, const QVariant& fallback = {}) const;
    bool contains(const QString& key) const;

    /// 写入并立刻 sync 落盘
    void storeRaw(const QString& key, const QVariant& value);

private:
    SettingsStore* store_ = nullptr;
};

} // namespace ui
} // namespace cpap
