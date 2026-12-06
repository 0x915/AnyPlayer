// SPDX-License-Identifier: LGPL-2.1-or-later
// 全局多语言：基于 Qt 的 QTranslator（LGPL）。
// 目录格式用 JSON（{"原文": "译文"}），无需 lrelease 工具链；
// 放在 <程序目录>/translations/<语言>.json，内置的在 :/i18n/<语言>.json。
// QML 侧继续用 qsTr()，切换语言后由 QQmlEngine::retranslate() 重新求值。
#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTranslator>

namespace cpap {

class SettingsStore;

/// 从 JSON 目录表里查译文的 QTranslator（没查到返回空 → Qt 用原文）
class CatalogTranslator : public QTranslator {
public:
    explicit CatalogTranslator(QObject* parent = nullptr);

    bool loadCatalog(const QString& filePath);
    bool isEmpty() const { return map_.isEmpty(); }

    QString translate(const char* context, const char* sourceText, const char* disambiguation,
                      int n) const override;

private:
    QHash<QString, QString> map_;
};

class TranslationManager : public QObject {
    Q_OBJECT
    /// 当前语言代码（如 zh_CN）；写入即落盘
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged)
    Q_PROPERTY(QStringList availableLanguages READ availableLanguages NOTIFY languageChanged)

public:
    explicit TranslationManager(SettingsStore* settings, QObject* parent = nullptr);

    QString language() const { return language_; }
    void setLanguage(const QString& code);

    /// 可用的语言代码（内置 + 程序目录 translations/*.json）
    QStringList availableLanguages() const;

    /// 语言代码 → 显示名
    Q_INVOKABLE QString displayName(const QString& code) const;

signals:
    void languageChanged();

private:
    QString catalogPath(const QString& code) const;
    void apply();

    SettingsStore* settings_ = nullptr;
    QString language_;
    CatalogTranslator* translator_ = nullptr;
};

} // namespace cpap
