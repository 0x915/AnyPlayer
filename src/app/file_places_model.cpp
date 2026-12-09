// SPDX-License-Identifier: LGPL-2.1-or-later
#include "file_places_model.h"

#include "platform/platform.h"
#include "settings_store.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>

namespace cpap::files {

namespace {

QJsonArray readPlaceArray(cpap::SettingsStore* settings, const QString& key)
{
    if (!settings)
        return {};
    const QString raw = settings->get(key, QStringLiteral("[]")).toString();
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isArray())
        return {};
    return doc.array();
}

void writePlaceArray(cpap::SettingsStore* settings, const QString& key, const QJsonArray& array)
{
    if (!settings)
        return;
    settings->set(key, QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact)));
}

QString placePath(const QJsonObject& object)
{
    return object.value(QStringLiteral("path")).toString();
}

QString sizeSummary(const QVariantMap& volume)
{
    const qint64 free = volume.value(QStringLiteral("free")).toLongLong();
    const qint64 total = volume.value(QStringLiteral("total")).toLongLong();
    if (total <= 0)
        return {};
    const QLocale locale;
    return QCoreApplication::translate("FilePlacesModel", "可用 %1 / %2")
        .arg(locale.formattedDataSize(free, 1, QLocale::DataSizeTraditionalFormat),
             locale.formattedDataSize(total, 1, QLocale::DataSizeTraditionalFormat));
}

} // namespace

FilePlacesModel::FilePlacesModel(QObject* parent)
    : QAbstractListModel(parent)
{
    reload();
}

void FilePlacesModel::setSettings(cpap::SettingsStore* settings)
{
    if (settings == settings_)
        return;
    if (settingsConnection_)
        disconnect(settingsConnection_);
    settings_ = settings;
    if (settings_) {
        // 两个文件浏览器各有一份位置模型：任一实例增删收藏/网络位置，
        // 另一份通过设置变化信号跟着刷新。
        settingsConnection_ = connect(settings_, &cpap::SettingsStore::changed, this,
                                      [this](const QString& key) {
                                          if (key == QLatin1String("files/favorites")
                                              || key == QLatin1String("files/shares"))
                                              reload();
                                      });
    }
    emit settingsChanged();
    reload();
}

int FilePlacesModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return static_cast<int>(items_.size());
}

QVariant FilePlacesModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= items_.size())
        return {};
    const Item& item = items_.at(index.row());
    switch (role) {
    case NameRole:
        return item.name;
    case PathRole:
        return item.path;
    case KindRole:
        return item.kind;
    case SectionRole:
        return item.section;
    case SubtitleRole:
        return item.subtitle;
    case RemovableRole:
        return item.removable;
    case IsDirRole:
        return item.isDir;
    default:
        return {};
    }
}

QHash<int, QByteArray> FilePlacesModel::roleNames() const
{
    return {
        {NameRole, "name"},
        {PathRole, "path"},
        {KindRole, "kind"},
        {SectionRole, "section"},
        {SubtitleRole, "subtitle"},
        {RemovableRole, "removable"},
        {IsDirRole, "isDir"},
    };
}

void FilePlacesModel::reload()
{
    QVector<Item> items;

    // 收藏（目录或文件）
    const QJsonArray favorites = readPlaceArray(settings_, QStringLiteral("files/favorites"));
    for (const QJsonValue& value : favorites) {
        const QJsonObject object = value.toObject();
        const QString path = object.value(QStringLiteral("path")).toString();
        if (path.isEmpty())
            continue;
        const QFileInfo info(path);
        QString name = object.value(QStringLiteral("name")).toString();
        if (name.isEmpty())
            name = info.fileName().isEmpty() ? path : info.fileName();
        items.append(Item{name, path, QStringLiteral("favorite"), tr("收藏"), path, true,
                          info.isDir()});
    }

    // 常用位置（主目录 / 桌面 / 下载 / 视频 / 音乐 / 图片）
    const QVariantMap locations = cpap::platform().standardLocations();
    const struct {
        const char* key;
        QString label;
    } locationSpecs[] = {
        {"home", tr("主目录")},   {"desktop", tr("桌面")},
        {"downloads", tr("下载")}, {"videos", tr("视频")},
        {"music", tr("音乐")},     {"pictures", tr("图片")},
    };
    for (const auto& spec : locationSpecs) {
        const QString key = QString::fromLatin1(spec.key);
        if (!locations.contains(key))
            continue;
        const QString path = locations.value(key).toString();
        if (path.isEmpty())
            continue;
        items.append(Item{spec.label, path, QStringLiteral("standard"), tr("常用位置"), path,
                          false, true});
    }

    // 磁盘 / 卷
    const QVariantList volumes = cpap::platform().storageVolumes();
    for (const QVariant& value : volumes) {
        const QVariantMap volume = value.toMap();
        const QString path = volume.value(QStringLiteral("path")).toString();
        if (path.isEmpty())
            continue;
        const QString label = volume.value(QStringLiteral("label")).toString();
        const QString summary = sizeSummary(volume);
        QString subtitle = label;
        if (!summary.isEmpty())
            subtitle = subtitle.isEmpty() ? summary : subtitle + QStringLiteral(" · ") + summary;
        items.append(Item{path, path, QStringLiteral("volume"), tr("磁盘"), subtitle, false, true});
    }

    // 网络位置（UNC / smb:// 等，实际能否访问由平台 / 系统决定）
    const QJsonArray shares = readPlaceArray(settings_, QStringLiteral("files/shares"));
    for (const QJsonValue& value : shares) {
        const QJsonObject object = value.toObject();
        const QString path = object.value(QStringLiteral("path")).toString();
        if (path.isEmpty())
            continue;
        QString name = object.value(QStringLiteral("name")).toString();
        if (name.isEmpty())
            name = path;
        items.append(Item{name, path, QStringLiteral("share"), tr("网络位置"), path, true, true});
    }

    beginResetModel();
    items_ = std::move(items);
    endResetModel();
    emit countChanged();
}

void FilePlacesModel::addFavorite(const QString& path, const QString& name)
{
    const QString normalized = QDir::fromNativeSeparators(path.trimmed());
    if (normalized.isEmpty())
        return;
    QJsonArray favorites = readPlaceArray(settings_, QStringLiteral("files/favorites"));
    for (const QJsonValue& value : favorites) {
        if (placePath(value.toObject()).compare(normalized, Qt::CaseInsensitive) == 0)
            return;   // 已收藏
    }
    QString display = name.trimmed();
    if (display.isEmpty()) {
        display = QFileInfo(normalized).fileName();
        if (display.isEmpty())
            display = normalized;
    }
    QJsonObject object;
    object.insert(QStringLiteral("name"), display);
    object.insert(QStringLiteral("path"), normalized);
    favorites.append(object);
    writePlaceArray(settings_, QStringLiteral("files/favorites"), favorites);
}

void FilePlacesModel::removeFavorite(const QString& path)
{
    QJsonArray favorites = readPlaceArray(settings_, QStringLiteral("files/favorites"));
    QJsonArray kept;
    bool changed = false;
    for (const QJsonValue& value : favorites) {
        if (placePath(value.toObject()).compare(path, Qt::CaseInsensitive) == 0) {
            changed = true;
            continue;
        }
        kept.append(value);
    }
    if (!changed)
        return;
    writePlaceArray(settings_, QStringLiteral("files/favorites"), kept);
}

void FilePlacesModel::addShare(const QString& name, const QString& path)
{
    const QString normalized = path.trimmed();
    if (normalized.isEmpty())
        return;
    QJsonArray shares = readPlaceArray(settings_, QStringLiteral("files/shares"));
    for (const QJsonValue& value : shares) {
        if (placePath(value.toObject()) == normalized)
            return;
    }
    QJsonObject object;
    object.insert(QStringLiteral("name"), name.trimmed().isEmpty() ? normalized : name.trimmed());
    object.insert(QStringLiteral("path"), normalized);
    shares.append(object);
    writePlaceArray(settings_, QStringLiteral("files/shares"), shares);
}

void FilePlacesModel::removeShare(const QString& path)
{
    QJsonArray shares = readPlaceArray(settings_, QStringLiteral("files/shares"));
    QJsonArray kept;
    bool changed = false;
    for (const QJsonValue& value : shares) {
        if (placePath(value.toObject()) == path) {
            changed = true;
            continue;
        }
        kept.append(value);
    }
    if (!changed)
        return;
    writePlaceArray(settings_, QStringLiteral("files/shares"), kept);
}

bool FilePlacesModel::isFavorite(const QString& path) const
{
    const QJsonArray favorites = readPlaceArray(settings_, QStringLiteral("files/favorites"));
    for (const QJsonValue& value : favorites) {
        if (placePath(value.toObject()).compare(path, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

QString FilePlacesModel::defaultPath() const
{
    // 常用位置里的主目录优先，其次第一个卷。
    for (const Item& item : items_) {
        if (item.kind == QLatin1String("standard"))
            return item.path;
    }
    for (const Item& item : items_) {
        if (item.kind == QLatin1String("volume"))
            return item.path;
    }
    return {};
}

} // namespace cpap::files
