// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 文件管理器的薄模型层（doc/20 §5）：
//   目录列举 / 文件类型过滤 / 元数据排序 / 「视频 + 字幕·音轨」按主干聚合 / 本层或递归搜索。
//
// 只用 Qt 自带积木（QDir / QFileInfo / QFileSystemWatcher / QDirIterator），
// 不含平台判断，也不引入任何第三方文件管理器控件 —— 分组折叠与递归搜索这两件事
// 在任何现成控件里都不可控，而这一层只有几百行。
#pragma once

#include <QAbstractListModel>
#include <QCollator>
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVector>

#include <string>

namespace cpap::files {

/// 条目类型（决定图标与「媒体 + 字幕」过滤方案）。
enum class EntryKind { Directory, Video, Audio, Subtitle, Other };

/// 一个目录条目（对应磁盘上的一个文件或目录）。
struct FileEntry {
    QString name;
    QString path;
    QString stem;     ///< 去掉最后一个扩展名的主干（`x.chs.srt` → `x.chs`）
    QString suffix;   ///< 小写扩展名，不含点
    qint64 size = 0;
    QDateTime modified;
    bool isDir = false;
    EntryKind kind = EntryKind::Other;
};

/// 一条展示行：目录 / 独立文件 / 「视频组」的组头或组内子项。
struct FileRow {
    FileEntry entry;
    bool isGroup = false;    ///< 该行是视频组头（有附属字幕/音轨），可折叠
    bool isChild = false;    ///< 该行是组内子项
    QString groupKey;        ///< 组键（视频主干小写）；非组行 / 非子项为空
    int childCount = 0;
    bool expanded = false;
    int depth = 0;           ///< 0 = 顶层，1 = 组内子项
};

/// 按扩展名判定类型（目录优先）。
EntryKind kindForFile(const QString& name, bool isDir);
/// 角色用的短名："dir" / "video" / "audio" / "subtitle" / "file"。
QString entryKindName(EntryKind kind);
/// 人类可读的大小（本地化；目录返回空）。
QString formatSize(qint64 bytes);

class FileListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString directory READ directory WRITE setDirectory NOTIFY directoryChanged)
    /// 过滤方案："media+sub"（默认）/ "video" / "audio" / "subtitle" / "all"
    Q_PROPERTY(QString filterMode READ filterMode WRITE setFilterMode NOTIFY filterChanged)
    /// 名称包含（不区分大小写；空 = 不过滤）
    Q_PROPERTY(QString nameQuery READ nameQuery WRITE setNameQuery NOTIFY filterChanged)
    /// 排序字段："name" / "type" / "size" / "modified"
    Q_PROPERTY(QString sortField READ sortField WRITE setSortField NOTIFY sortChanged)
    Q_PROPERTY(bool sortDescending READ sortDescending WRITE setSortDescending NOTIFY sortChanged)
    /// 按主干把字幕/音轨折叠到视频组下
    Q_PROPERTY(bool groupRelated READ groupRelated WRITE setGroupRelated NOTIFY groupRelatedChanged)
    /// 搜索范围："here"（当前目录，随输入即时过滤）/ "recursive"（递归子目录，工作线程）
    Q_PROPERTY(QString searchScope READ searchScope WRITE setSearchScope NOTIFY searchChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchingChanged)
    /// 当前目录是否是自带客户端处理的网络位置（smb/sftp/ftp/ftps/http/https）
    Q_PROPERTY(bool networkMode READ networkMode NOTIFY networkModeChanged)
    Q_PROPERTY(bool truncated READ truncated NOTIFY statusTextChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusTextChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY errorTextChanged)
    Q_PROPERTY(QString parentDirectory READ parentDirectory NOTIFY directoryChanged)
    Q_PROPERTY(bool atRoot READ atRoot NOTIFY directoryChanged)
    Q_PROPERTY(bool hasGroups READ hasGroups NOTIFY rowsChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        PathRole,
        IsDirRole,
        KindRole,
        SizeRole,
        SizeTextRole,
        ModifiedRole,
        ModifiedTextRole,
        TypeTextRole,
        SuffixRole,
        StemRole,
        IsGroupRole,
        IsChildRole,
        DepthRole,
        ChildCountRole,
        ExpandedRole,
        GroupKeyRole,
    };
    Q_ENUM(Roles)

    explicit FileListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString directory() const { return directory_; }
    void setDirectory(const QString& path);

    QString filterMode() const { return filterMode_; }
    void setFilterMode(const QString& mode);

    QString nameQuery() const { return nameQuery_; }
    void setNameQuery(const QString& query);

    QString sortField() const { return sortField_; }
    void setSortField(const QString& field);

    bool sortDescending() const { return sortDescending_; }
    void setSortDescending(bool descending);

    bool groupRelated() const { return groupRelated_; }
    void setGroupRelated(bool enabled);

    QString searchScope() const { return searchScope_; }
    void setSearchScope(const QString& scope);

    bool searching() const { return searching_; }
    bool networkMode() const { return networkMode_; }
    bool truncated() const { return truncated_; }
    int count() const { return static_cast<int>(rows_.size()); }
    QString statusText() const { return statusText_; }
    QString errorText() const { return errorText_; }
    QString parentDirectory() const;
    bool atRoot() const;
    bool hasGroups() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void goUp();
    Q_INVOKABLE void toggleGroup(const QString& groupKey);
    Q_INVOKABLE void setAllGroupsExpanded(bool expanded);
    Q_INVOKABLE QString pathAt(int row) const;
    Q_INVOKABLE bool isDirAt(int row) const;
    Q_INVOKABLE QString kindAt(int row) const;

    /// 内部接口：搜索 / 网络列举工作线程把结果投递回 GUI 线程（generation 用于丢弃过期结果）。
    void applySearchResults(quint64 generation, QVector<FileEntry> entries, bool truncated);
    void applyNetworkList(quint64 generation, QVector<FileEntry> entries, bool ok,
                          std::string error);

signals:
    void directoryChanged();
    void filterChanged();
    void sortChanged();
    void groupRelatedChanged();
    void searchChanged();
    void searchingChanged();
    void networkModeChanged();
    void countChanged();
    void statusTextChanged();
    void errorTextChanged();
    void rowsChanged();

private:
    void reload();
    void rebuildRows();
    void startRecursiveSearch();
    void startNetworkList();
    void watchDirectory();
    void setSearching(bool value);
    void updateStatusText();
    QVector<FileEntry> readDirectory() const;

    QString directory_;
    QString filterMode_ = QStringLiteral("media+sub");
    QString nameQuery_;
    QString sortField_ = QStringLiteral("name");
    bool sortDescending_ = false;
    bool groupRelated_ = true;
    QString searchScope_ = QStringLiteral("here");
    bool searching_ = false;
    bool truncated_ = false;
    bool networkMode_ = false;

    QVector<FileEntry> entries_;
    QVector<FileRow> rows_;
    QSet<QString> collapsed_;   ///< 已折叠的视频组主干（小写）
    QString statusText_;
    QString errorText_;

    QFileSystemWatcher watcher_;
    QTimer refreshTimer_;
    QTimer searchTimer_;
    QCollator collator_;
    quint64 searchGeneration_ = 0;
    quint64 networkGeneration_ = 0;
};

} // namespace cpap::files
