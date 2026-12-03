// SPDX-License-Identifier: LGPL-2.1-or-later
#include "settings_store.h"

namespace cpap {

SettingsStore::SettingsStore(QObject* parent) : QObject(parent) {}

QVariant SettingsStore::get(const QString& key, const QVariant& fallback) const {
    const QVariant stored = settings_.value(key, fallback);
    if (!fallback.isValid()) return stored;
    // QSettings 在 Windows 把 bool 存成字符串（"true"/"false"）。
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

} // namespace cpap
