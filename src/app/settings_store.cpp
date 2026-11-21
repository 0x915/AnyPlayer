// SPDX-License-Identifier: LGPL-2.1-or-later
#include "settings_store.h"

namespace cpap {

SettingsStore::SettingsStore(QObject* parent) : QObject(parent) {}

QVariant SettingsStore::get(const QString& key, const QVariant& fallback) const {
    return settings_.value(key, fallback);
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
