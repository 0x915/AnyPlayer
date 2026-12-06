// SPDX-License-Identifier: LGPL-2.1-or-later
#include "persistence_manager.h"

#include "settings_store.h"

namespace cpap::ui {

PersistenceManager::PersistenceManager(SettingsStore* store) : store_(store) {}

QString PersistenceManager::filePath() const {
    return store_ ? store_->filePath() : QString();
}

QObject* PersistenceManager::ownerObject() const {
    return store_;
}

QVariant PersistenceManager::raw(const QString& key, const QVariant& fallback) const {
    return store_ ? store_->get(key, fallback) : fallback;
}

bool PersistenceManager::contains(const QString& key) const {
    return store_ ? store_->contains(key) : false;
}

void PersistenceManager::storeRaw(const QString& key, const QVariant& value) {
    if (!store_)
        return;
    store_->set(key, value);
    store_->sync();   // 即改即写：崩溃也不丢
}

} // namespace cpap::ui
