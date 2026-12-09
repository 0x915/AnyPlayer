// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 文件管理器的「位置」列表（doc/20 §5）：收藏 / 常用位置 / 磁盘 / 网络位置。
// 收藏与网络位置存设置（JSON），磁盘与常用位置来自 cpap::Platform（不直接碰系统 API）。
#pragma once

#include <QAbstractListModel>
#include <QMetaObject>
#include <QString>
#include <QVector>

namespace cpap {

class SettingsStore;

namespace files {

class FilePlacesModel : public QAbstractListModel {
    Q_OBJECT
    /// 设置存储（收藏与网络位置持久化）；QML 里赋 app.settings。
    Q_PROPERTY(cpap::SettingsStore* settings READ settings WRITE setSettings NOTIFY settingsChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        PathRole,
        KindRole,
        SectionRole,
        SubtitleRole,
        RemovableRole,
        IsDirRole,
    };
    Q_ENUM(Roles)

    explicit FilePlacesModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    cpap::SettingsStore* settings() const { return settings_; }
    void setSettings(cpap::SettingsStore* settings);

    int count() const { return static_cast<int>(items_.size()); }

    Q_INVOKABLE void reload();
    Q_INVOKABLE void addFavorite(const QString& path, const QString& name = {});
    Q_INVOKABLE void removeFavorite(const QString& path);
    Q_INVOKABLE void addShare(const QString& name, const QString& path);
    Q_INVOKABLE void removeShare(const QString& path);
    Q_INVOKABLE bool isFavorite(const QString& path) const;
    Q_INVOKABLE QString defaultPath() const;

signals:
    void settingsChanged();
    void countChanged();

private:
    struct Item {
        QString name;
        QString path;
        QString kind;      ///< "favorite" / "standard" / "volume" / "share"
        QString section;   ///< 分组标题（ListView.section 用）
        QString subtitle;
        bool removable = false;
        bool isDir = false;
    };

    QVector<Item> items_;
    cpap::SettingsStore* settings_ = nullptr;
    QMetaObject::Connection settingsConnection_;
};

} // namespace files
} // namespace cpap
