// SPDX-License-Identifier: LGPL-2.1-or-later
#include "settings_store.h"

#include "platform/platform.h"

#include <QDebug>
#include <QFileInfo>
#include <QVariantMap>

namespace cpap {

SettingsStore::SettingsStore(const QString& filePath, QObject* parent)
    : QObject(parent),
      filePath_(filePath),
      settings_(filePath, QSettings::IniFormat) {}

QVariant SettingsStore::get(const QString& key, const QVariant& fallback) const {
    const QVariant stored = settings_.value(key, fallback);
    if (!fallback.isValid()) return stored;
    // INI 里数字/布尔会以字符串形式保存。
    // 按 fallback 的类型转换，避免 QML 里 "false" 被当作真值。
    switch (fallback.typeId()) {
    case QMetaType::Bool: return stored.toBool();
    case QMetaType::Int: return stored.toInt();
    case QMetaType::UInt: return stored.toUInt();
    case QMetaType::LongLong: return stored.toLongLong();
    case QMetaType::Double: return stored.toDouble();
    case QMetaType::Float: return stored.toFloat();
    case QMetaType::QString: return stored.toString();
    default: return stored;
    }
}

void SettingsStore::set(const QString& key, const QVariant& value) {
    if (settings_.value(key) == value) return;
    settings_.setValue(key, value);
    emit changed(key, value);
}

bool SettingsStore::contains(const QString& key) const {
    return settings_.contains(key);
}

void SettingsStore::sync() {
    settings_.sync();
}

void SettingsStore::migrateFromLegacyStore() {
    // 新配置文件已存在就不再迁移，避免覆盖用户后来的修改。
    // 老配置在哪、怎么读由平台类负责（Windows 是注册表）。
    if (QFileInfo::exists(filePath_))
        return;

    const QVariantMap legacy = cpap::platform().legacySettings();
    if (legacy.isEmpty())
        return;
    for (auto it = legacy.constBegin(); it != legacy.constEnd(); ++it)
        settings_.setValue(it.key(), it.value());
    settings_.sync();
    qInfo("[cpap] 已把 %d 项旧配置迁移到 %s", int(legacy.size()), qPrintable(filePath_));
}

} // namespace cpap
