// SPDX-License-Identifier: LGPL-2.1-or-later
#include "translation_manager.h"

#include "settings_store.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTranslator>

namespace cpap {

CatalogTranslator::CatalogTranslator(QObject* parent) : QTranslator(parent) {}

bool CatalogTranslator::loadCatalog(const QString& filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return false;

    map_.clear();
    const QJsonObject obj = doc.object();
    for (auto it = obj.begin(); it != obj.end(); ++it)
        map_.insert(it.key(), it.value().toString());
    return true;
}

QString CatalogTranslator::translate(const char* context, const char* sourceText,
                                     const char* disambiguation, int n) const {
    Q_UNUSED(context);
    Q_UNUSED(disambiguation);
    Q_UNUSED(n);
    if (!sourceText)
        return {};
    return map_.value(QString::fromUtf8(sourceText));
}

TranslationManager::TranslationManager(SettingsStore* settings, QObject* parent)
    : QObject(parent),
      settings_(settings),
      language_(settings_ ? settings_->get("ui/language", QStringLiteral("zh_CN")).toString()
                          : QStringLiteral("zh_CN")) {
    translator_ = new CatalogTranslator(this);
    apply();
}

QString TranslationManager::catalogPath(const QString& code) const {
    // 先看程序目录下的外部目录（用户可自行添加语言），再看内置资源
    const QString external = QCoreApplication::applicationDirPath()
                             + QStringLiteral("/translations/") + code + QStringLiteral(".json");
    if (QFileInfo::exists(external))
        return external;
    const QString builtin = QStringLiteral(":/translations/") + code + QStringLiteral(".json");
    if (QFileInfo::exists(builtin))
        return builtin;
    return {};
}

void TranslationManager::setLanguage(const QString& code) {
    if (code.isEmpty() || code == language_)
        return;
    language_ = code;
    if (settings_)
        settings_->set(QStringLiteral("ui/language"), code);   // 即改即写
    apply();
    emit languageChanged();
}

void TranslationManager::apply() {
    if (QCoreApplication* app = QCoreApplication::instance()) {
        if (translator_)
            app->removeTranslator(translator_);
    }
    const QString path = catalogPath(language_);
    if (!path.isEmpty() && translator_->loadCatalog(path)) {
        if (QCoreApplication* app = QCoreApplication::instance())
            app->installTranslator(translator_);
    }
}

QStringList TranslationManager::availableLanguages() const {
    QStringList codes{QStringLiteral("zh_CN")};
    const QDir dir(QCoreApplication::applicationDirPath() + QStringLiteral("/translations"));
    const QStringList files = dir.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
    for (const QString& name : files) {
        const QString code = QFileInfo(name).completeBaseName();
        if (!codes.contains(code))
            codes.append(code);
    }
    return codes;
}

QString TranslationManager::displayName(const QString& code) const {
    if (code == QLatin1String("zh_CN")) return tr("简体中文");
    if (code == QLatin1String("zh_TW")) return tr("繁體中文");
    if (code == QLatin1String("en")) return tr("English");
    return code;
}

} // namespace cpap
