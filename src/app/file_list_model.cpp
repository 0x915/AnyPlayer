// SPDX-License-Identifier: LGPL-2.1-or-later
#include "file_list_model.h"

#include <QCollator>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QLocale>
#include <QMetaObject>
#include <QPointer>
#include <QRunnable>
#include <QThreadPool>

#include <algorithm>
#include <vector>

#include "cpap/pipeline/net_file.h"

namespace cpap::files {

namespace {

constexpr int kMaxSearchResults = 2000;

const QSet<QString>& videoSuffixes()
{
    static const QSet<QString> set{
        QStringLiteral("mp4"),  QStringLiteral("mkv"),  QStringLiteral("webm"),
        QStringLiteral("mov"),  QStringLiteral("avi"),  QStringLiteral("wmv"),
        QStringLiteral("ts"),   QStringLiteral("m2ts"), QStringLiteral("mts"),
        QStringLiteral("flv"),  QStringLiteral("m4v"),  QStringLiteral("mpg"),
        QStringLiteral("mpeg"), QStringLiteral("ogv"),  QStringLiteral("3gp"),
        QStringLiteral("rmvb"), QStringLiteral("vob"),  QStringLiteral("m2v"),
    };
    return set;
}

const QSet<QString>& audioSuffixes()
{
    static const QSet<QString> set{
        QStringLiteral("mp3"),  QStringLiteral("flac"), QStringLiteral("aac"),
        QStringLiteral("m4a"),  QStringLiteral("opus"), QStringLiteral("wav"),
        QStringLiteral("ogg"),  QStringLiteral("wma"),  QStringLiteral("ape"),
        QStringLiteral("dts"),  QStringLiteral("ac3"),  QStringLiteral("mka"),
        QStringLiteral("aiff"), QStringLiteral("alac"), QStringLiteral("wv"),
    };
    return set;
}

const QSet<QString>& subtitleSuffixes()
{
    static const QSet<QString> set{
        QStringLiteral("ass"), QStringLiteral("ssa"), QStringLiteral("srt"),
        QStringLiteral("sub"), QStringLiteral("idx"), QStringLiteral("sup"),
        QStringLiteral("vtt"), QStringLiteral("smi"), QStringLiteral("sami"),
    };
    return set;
}

/// 文件是否通过了过滤方案（目录始终通过）。
bool filterAllowsName(const QString& name, bool isDir, const QString& mode)
{
    if (isDir || mode == QLatin1String("all"))
        return true;
    const QString suffix = QFileInfo(name).suffix().toLower();
    if (mode == QLatin1String("video"))
        return videoSuffixes().contains(suffix);
    if (mode == QLatin1String("audio"))
        return audioSuffixes().contains(suffix);
    if (mode == QLatin1String("subtitle"))
        return subtitleSuffixes().contains(suffix);
    // "media+sub" / 未知值：媒体 + 字幕
    return videoSuffixes().contains(suffix) || audioSuffixes().contains(suffix)
           || subtitleSuffixes().contains(suffix);
}

FileEntry makeEntry(const QFileInfo& info)
{
    FileEntry entry;
    entry.name = info.fileName();
    entry.path = info.absoluteFilePath();
    entry.isDir = info.isDir();
    entry.suffix = info.suffix().toLower();
    entry.stem = info.completeBaseName();
    entry.size = entry.isDir ? 0 : info.size();
    entry.modified = info.lastModified();
    entry.kind = kindForFile(entry.name, entry.isDir);
    return entry;
}

/// 递归搜索跳过隐藏目录里的内容（`.git` / `.thumbnails` …）。
bool hasHiddenSegment(const QString& relativePath)
{
    const QStringList parts = relativePath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString& part : parts) {
        if (part.startsWith(QLatin1Char('.')))
            return true;
    }
    return false;
}

/// 递归搜索工作项：QDirIterator 全程在工作线程，结果按 generation 丢弃过期项。
class SearchTask : public QRunnable {
public:
    SearchTask(QPointer<FileListModel> model, quint64 generation, QString root, QString query,
               QString filterMode)
        : model_(std::move(model))
        , generation_(generation)
        , root_(std::move(root))
        , query_(std::move(query))
        , filterMode_(std::move(filterMode))
    {
    }

    void run() override
    {
        QVector<FileEntry> found;
        bool truncated = false;
        const QDir rootDir(root_);
        QDirIterator it(root_,
                        QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            const QFileInfo info = it.fileInfo();
            const QString name = info.fileName();
            if (name.isEmpty() || name.startsWith(QLatin1Char('.')))
                continue;
            if (hasHiddenSegment(rootDir.relativeFilePath(info.absoluteFilePath())))
                continue;
            if (!filterAllowsName(name, info.isDir(), filterMode_))
                continue;
            if (!name.contains(query_, Qt::CaseInsensitive))
                continue;
            found.append(makeEntry(info));
            if (found.size() >= kMaxSearchResults) {
                truncated = true;
                break;
            }
        }

        FileListModel* model = model_.data();
        if (!model)
            return;
        QMetaObject::invokeMethod(
            model,
            [model, generation = generation_, entries = std::move(found), truncated]() mutable {
                model->applySearchResults(generation, std::move(entries), truncated);
            },
            Qt::QueuedConnection);
    }

private:
    QPointer<FileListModel> model_;
    quint64 generation_;
    QString root_;
    QString query_;
    QString filterMode_;
};

/// 网络目录列举工作项：SMB/SFTP/FTP/WebDAV 的阻塞 I/O 在工作线程完成。
class NetListTask : public QRunnable {
public:
    NetListTask(QPointer<FileListModel> model, quint64 generation, cpap::net::Url url,
                QString filterMode)
        : model_(std::move(model)),
          generation_(generation),
          url_(std::move(url)),
          filterMode_(std::move(filterMode)) {}

    void run() override
    {
        std::string error;
        std::vector<cpap::net::DirEntry> entries;
        bool ok = false;
        auto fileSystem = cpap::net::createFileSystem(url_.scheme, &error);
        if (fileSystem)
            ok = fileSystem->list(url_, &entries, &error);

        FileListModel* model = model_.data();
        if (!model)
            return;
        const QString filterMode = filterMode_;
        QMetaObject::invokeMethod(
            model,
            [model, generation = generation_, entries = std::move(entries), ok,
             error = std::move(error), filterMode]() mutable {
                QVector<FileEntry> converted;
                converted.reserve(static_cast<int>(entries.size()));
                for (cpap::net::DirEntry& item : entries) {
                    const QString name = QString::fromStdString(item.name);
                    if (name.isEmpty() || name.startsWith(QLatin1Char('.')))
                        continue;
                    if (!filterAllowsName(name, item.isDir, filterMode))
                        continue;
                    FileEntry entry;
                    entry.name = name;
                    entry.path = QString::fromStdString(item.url);
                    entry.isDir = item.isDir;
                    entry.kind = kindForFile(name, item.isDir);
                    const QFileInfo info(name);
                    entry.stem = info.completeBaseName();
                    entry.suffix = info.suffix();
                    entry.size = item.isDir ? 0 : item.size;
                    if (item.modified > 0)
                        entry.modified = QDateTime::fromSecsSinceEpoch(item.modified);
                    converted.append(entry);
                }
                model->applyNetworkList(generation, std::move(converted), ok,
                                        std::move(error));
            },
            Qt::QueuedConnection);
    }

private:
    QPointer<FileListModel> model_;
    quint64 generation_;
    cpap::net::Url url_;
    QString filterMode_;
};

} // namespace

EntryKind kindForFile(const QString& name, bool isDir)
{
    if (isDir)
        return EntryKind::Directory;
    const QString suffix = QFileInfo(name).suffix().toLower();
    if (videoSuffixes().contains(suffix))
        return EntryKind::Video;
    if (audioSuffixes().contains(suffix))
        return EntryKind::Audio;
    if (subtitleSuffixes().contains(suffix))
        return EntryKind::Subtitle;
    return EntryKind::Other;
}

QString entryKindName(EntryKind kind)
{
    switch (kind) {
    case EntryKind::Directory:
        return QStringLiteral("dir");
    case EntryKind::Video:
        return QStringLiteral("video");
    case EntryKind::Audio:
        return QStringLiteral("audio");
    case EntryKind::Subtitle:
        return QStringLiteral("subtitle");
    case EntryKind::Other:
        break;
    }
    return QStringLiteral("file");
}

QString formatSize(qint64 bytes)
{
    return QLocale().formattedDataSize(std::max<qint64>(0, bytes), 1,
                                       QLocale::DataSizeTraditionalFormat);
}

FileListModel::FileListModel(QObject* parent)
    : QAbstractListModel(parent)
{
    collator_.setNumericMode(true);
    collator_.setCaseSensitivity(Qt::CaseInsensitive);

    refreshTimer_.setSingleShot(true);
    refreshTimer_.setInterval(180);
    connect(&refreshTimer_, &QTimer::timeout, this, &FileListModel::reload);

    searchTimer_.setSingleShot(true);
    searchTimer_.setInterval(280);
    connect(&searchTimer_, &QTimer::timeout, this, &FileListModel::reload);

    connect(&watcher_, &QFileSystemWatcher::directoryChanged, &refreshTimer_,
            qOverload<>(&QTimer::start));
}

int FileListModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;
    return static_cast<int>(rows_.size());
}

QVariant FileListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rows_.size())
        return {};
    const FileRow& row = rows_.at(index.row());
    const FileEntry& entry = row.entry;
    switch (role) {
    case NameRole:
        return entry.name;
    case PathRole:
        return entry.path;
    case IsDirRole:
        return entry.isDir;
    case KindRole:
        return entryKindName(entry.kind);
    case SizeRole:
        return entry.size;
    case SizeTextRole:
        return entry.isDir ? QString() : formatSize(entry.size);
    case ModifiedRole:
        return entry.modified;
    case ModifiedTextRole:
        return entry.modified.isValid() ? QLocale().toString(entry.modified, QLocale::ShortFormat)
                                        : QString();
    case TypeTextRole:
        return entry.isDir ? QString() : entry.suffix.toUpper();
    case SuffixRole:
        return entry.suffix;
    case StemRole:
        return entry.stem;
    case IsGroupRole:
        return row.isGroup;
    case IsChildRole:
        return row.isChild;
    case DepthRole:
        return row.depth;
    case ChildCountRole:
        return row.childCount;
    case ExpandedRole:
        return row.expanded;
    case GroupKeyRole:
        return row.groupKey;
    default:
        return {};
    }
}

QHash<int, QByteArray> FileListModel::roleNames() const
{
    return {
        {NameRole, "name"},
        {PathRole, "path"},
        {IsDirRole, "isDir"},
        {KindRole, "kind"},
        {SizeRole, "sizeBytes"},
        {SizeTextRole, "sizeText"},
        {ModifiedRole, "modified"},
        {ModifiedTextRole, "modifiedText"},
        {TypeTextRole, "typeText"},
        {SuffixRole, "suffix"},
        {StemRole, "stem"},
        {IsGroupRole, "isGroup"},
        {IsChildRole, "isChild"},
        {DepthRole, "depth"},
        {ChildCountRole, "childCount"},
        {ExpandedRole, "expanded"},
        {GroupKeyRole, "groupKey"},
    };
}

void FileListModel::setDirectory(const QString& path)
{
    if (path == directory_)
        return;
    const bool network = cpap::net::isNetworkUrl(path.toStdString());
    QString cleaned = path;
    if (network) {
        std::string parseError;
        const cpap::net::Url parsed =
            cpap::net::Url::parse(path.toStdString(), &parseError);
        if (parsed.valid) {
            // URL 里带的 user:pass 收进内存凭据表，目录本身不再保存密码。
            if (!parsed.user.empty() || !parsed.password.empty()) {
                cpap::net::Credentials credentials;
                credentials.user = parsed.user;
                credentials.password = parsed.password;
                cpap::net::CredentialStore::instance().set(parsed.hostKey(), credentials);
            }
            cleaned = QString::fromStdString(parsed.str(false));
        }
    }
    if (cleaned == directory_)
        return;
    if (network != networkMode_) {
        networkMode_ = network;
        emit networkModeChanged();
    }
    directory_ = cleaned;
    collapsed_.clear();
    emit directoryChanged();
    reload();
}

void FileListModel::setFilterMode(const QString& mode)
{
    if (mode == filterMode_)
        return;
    filterMode_ = mode;
    emit filterChanged();
    reload();
}

void FileListModel::setNameQuery(const QString& query)
{
    if (query == nameQuery_)
        return;
    nameQuery_ = query;
    emit filterChanged();
    if (networkMode_) {
        // 网络目录不支持递归遍历；当前目录内即时过滤。
        rebuildRows();
        return;
    }
    if (searchScope_ == QLatin1String("recursive")) {
        if (nameQuery_.trimmed().isEmpty())
            reload();
        else {
            ++searchGeneration_;   // 立刻作废在途的旧搜索，避免旧结果短暂覆盖新输入
            searchTimer_.start();
        }
    } else {
        rebuildRows();
    }
}

void FileListModel::setSortField(const QString& field)
{
    if (field == sortField_)
        return;
    sortField_ = field;
    emit sortChanged();
    rebuildRows();
}

void FileListModel::setSortDescending(bool descending)
{
    if (descending == sortDescending_)
        return;
    sortDescending_ = descending;
    emit sortChanged();
    rebuildRows();
}

void FileListModel::setGroupRelated(bool enabled)
{
    if (enabled == groupRelated_)
        return;
    groupRelated_ = enabled;
    emit groupRelatedChanged();
    rebuildRows();
}

void FileListModel::setSearchScope(const QString& scope)
{
    const QString next = scope == QLatin1String("recursive") ? scope : QStringLiteral("here");
    if (next == searchScope_)
        return;
    searchScope_ = next;
    emit searchChanged();
    if (networkMode_) {
        rebuildRows();
        return;
    }
    reload();
}

QString FileListModel::parentDirectory() const
{
    if (directory_.isEmpty())
        return {};
    if (networkMode_) {
        std::string error;
        const cpap::net::Url url = cpap::net::Url::parse(directory_.toStdString(), &error);
        if (url.valid)
            return QString::fromStdString(url.parent());
        return {};
    }
    QDir dir(directory_);
    if (!dir.exists())
        dir = QDir(QFileInfo(directory_).absolutePath());
    if (dir.cdUp())
        return dir.absolutePath();
    return dir.absolutePath();
}

bool FileListModel::atRoot() const
{
    if (directory_.isEmpty())
        return true;
    if (networkMode_) {
        std::string error;
        const cpap::net::Url url = cpap::net::Url::parse(directory_.toStdString(), &error);
        return !url.valid || url.isRoot();
    }
    const QString up = parentDirectory();
    return up.isEmpty() || up.compare(directory_, Qt::CaseInsensitive) == 0;
}

bool FileListModel::hasGroups() const
{
    for (const FileRow& row : rows_) {
        if (row.isGroup)
            return true;
    }
    return false;
}

void FileListModel::refresh()
{
    reload();
}

void FileListModel::goUp()
{
    if (atRoot())
        return;
    setDirectory(parentDirectory());
}

void FileListModel::toggleGroup(const QString& groupKey)
{
    if (groupKey.isEmpty())
        return;
    if (collapsed_.contains(groupKey))
        collapsed_.remove(groupKey);
    else
        collapsed_.insert(groupKey);
    rebuildRows();
}

void FileListModel::setAllGroupsExpanded(bool expanded)
{
    if (expanded) {
        collapsed_.clear();
    } else {
        for (const FileRow& row : rows_) {
            if (row.isGroup)
                collapsed_.insert(row.groupKey);
        }
    }
    rebuildRows();
}

QString FileListModel::pathAt(int row) const
{
    if (row < 0 || row >= rows_.size())
        return {};
    return rows_.at(row).entry.path;
}

bool FileListModel::isDirAt(int row) const
{
    if (row < 0 || row >= rows_.size())
        return false;
    return rows_.at(row).entry.isDir;
}

QString FileListModel::kindAt(int row) const
{
    if (row < 0 || row >= rows_.size())
        return {};
    return entryKindName(rows_.at(row).entry.kind);
}

void FileListModel::applySearchResults(quint64 generation, QVector<FileEntry> entries,
                                       bool truncated)
{
    if (generation != searchGeneration_)
        return;
    entries_ = std::move(entries);
    truncated_ = truncated;
    setSearching(false);
    rebuildRows();
}

void FileListModel::applyNetworkList(quint64 generation, QVector<FileEntry> entries, bool ok,
                                     std::string error)
{
    if (generation != networkGeneration_)
        return;
    if (ok) {
        entries_ = std::move(entries);
        truncated_ = false;
        if (!errorText_.isEmpty()) {
            errorText_.clear();
            emit errorTextChanged();
        }
    } else {
        entries_.clear();
        errorText_ = tr("网络位置不可用：%1").arg(QString::fromStdString(error));
        emit errorTextChanged();
    }
    setSearching(false);
    rebuildRows();
}

void FileListModel::startNetworkList()
{
    ++networkGeneration_;
    ++searchGeneration_;   // 取消尚未返回的本地搜索
    searchTimer_.stop();

    std::string parseError;
    const cpap::net::Url url = cpap::net::Url::parse(directory_.toStdString(), &parseError);
    if (!url.valid) {
        entries_.clear();
        errorText_ = tr("网络地址无效：%1").arg(QString::fromStdString(parseError));
        emit errorTextChanged();
        setSearching(false);
        rebuildRows();
        return;
    }

    if (!errorText_.isEmpty()) {
        errorText_.clear();
        emit errorTextChanged();
    }
    entries_.clear();
    setSearching(true);
    rebuildRows();
    watchDirectory();

    QThreadPool::globalInstance()->start(new NetListTask(
        QPointer<FileListModel>(this), networkGeneration_, url, filterMode_));
}

void FileListModel::setSearching(bool value)
{
    if (searching_ == value)
        return;
    searching_ = value;
    emit searchingChanged();
    updateStatusText();
}

void FileListModel::watchDirectory()
{
    const QStringList watched = watcher_.directories();
    if (!watched.isEmpty())
        watcher_.removePaths(watched);
    if (networkMode_)
        return;
    if (!directory_.isEmpty() && QFileInfo(directory_).isDir())
        watcher_.addPath(directory_);
}

QVector<FileEntry> FileListModel::readDirectory() const
{
    QVector<FileEntry> out;
    if (directory_.isEmpty())
        return out;
    QDir dir(directory_);
    if (!dir.exists())
        return out;
    const QFileInfoList infos =
        dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::NoSort);
    out.reserve(infos.size());
    for (const QFileInfo& info : infos) {
        // QDir 的 Hidden 过滤在 Windows 上只认隐藏属性；以点开头的名字单独再挡一次。
        if (info.fileName().startsWith(QLatin1Char('.')))
            continue;
        if (!filterAllowsName(info.fileName(), info.isDir(), filterMode_))
            continue;
        out.append(makeEntry(info));
    }
    return out;
}

void FileListModel::reload()
{
    ++searchGeneration_;   // 取消尚未返回的搜索
    searchTimer_.stop();

    if (networkMode_) {
        startNetworkList();
        return;
    }

    const bool recursive =
        searchScope_ == QLatin1String("recursive") && !nameQuery_.trimmed().isEmpty();
    if (recursive) {
        startRecursiveSearch();
        return;
    }

    setSearching(false);
    truncated_ = false;

    QString error;
    if (directory_.isEmpty())
        error = tr("未选择目录");
    else if (!QFileInfo(directory_).isDir())
        error = tr("目录不存在：%1").arg(directory_);
    if (error != errorText_) {
        errorText_ = error;
        emit errorTextChanged();
    }

    entries_ = error.isEmpty() ? readDirectory() : QVector<FileEntry>();
    rebuildRows();
    watchDirectory();
}

void FileListModel::startRecursiveSearch()
{
    ++searchGeneration_;
    const quint64 generation = searchGeneration_;

    QString error;
    if (directory_.isEmpty())
        error = tr("未选择目录");
    else if (!QFileInfo(directory_).isDir())
        error = tr("目录不存在：%1").arg(directory_);
    if (error != errorText_) {
        errorText_ = error;
        emit errorTextChanged();
    }
    if (!error.isEmpty()) {
        entries_.clear();
        setSearching(false);
        rebuildRows();
        return;
    }

    truncated_ = false;
    entries_.clear();
    setSearching(true);
    rebuildRows();
    watchDirectory();

    QThreadPool::globalInstance()->start(new SearchTask(QPointer<FileListModel>(this), generation,
                                                        directory_, nameQuery_.trimmed(),
                                                        filterMode_));
}

void FileListModel::rebuildRows()
{
    // 搜索范围 = 递归且有关键词时，entries_ 来自工作线程（已按过滤方案 + 关键词筛过）。
    const bool recursiveResults =
        !networkMode_ && searchScope_ == QLatin1String("recursive")
        && !nameQuery_.trimmed().isEmpty();

    QVector<FileEntry> visible;
    visible.reserve(entries_.size());
    const QString query = nameQuery_.trimmed();
    for (const FileEntry& entry : entries_) {
        if (!recursiveResults && !query.isEmpty()
            && !entry.name.contains(query, Qt::CaseInsensitive))
            continue;
        visible.append(entry);
    }

    const QString sortField = sortField_;
    const bool descending = sortDescending_;
    const auto lessThan = [this, sortField, descending](const FileEntry& a, const FileEntry& b) {
        if (a.isDir != b.isDir)
            return a.isDir;   // 目录始终优先
        int cmp = 0;
        if (sortField == QLatin1String("size")) {
            cmp = a.size < b.size ? -1 : (a.size > b.size ? 1 : 0);
        } else if (sortField == QLatin1String("modified")) {
            cmp = a.modified < b.modified ? -1 : (a.modified > b.modified ? 1 : 0);
        } else if (sortField == QLatin1String("type")) {
            cmp = QString::compare(a.suffix, b.suffix, Qt::CaseInsensitive);
        }
        if (cmp == 0)
            cmp = collator_.compare(a.name, b.name);
        return descending ? (cmp > 0) : (cmp < 0);
    };
    std::stable_sort(visible.begin(), visible.end(), lessThan);

    QVector<FileRow> rows;
    rows.reserve(visible.size());

    // 递归搜索结果是跨目录的：同名主干不代表同一个视频，不聚合。
    const bool groupAllowed = groupRelated_ && !recursiveResults;
    if (!groupAllowed) {
        for (const FileEntry& entry : visible) {
            FileRow row;
            row.entry = entry;
            rows.append(row);
        }
    } else {
        QHash<QString, QVector<int>> videoIndices;   // 视频主干（小写）→ 下标
        for (int i = 0; i < visible.size(); ++i) {
            if (visible.at(i).kind == EntryKind::Video)
                videoIndices[visible.at(i).stem.toLower()].append(i);
        }

        QHash<QString, QVector<int>> children;   // 视频主干 → 附属条目下标
        QVector<bool> consumed(visible.size(), false);
        if (!videoIndices.isEmpty()) {
            const QStringList stems = videoIndices.keys();
            for (int i = 0; i < visible.size(); ++i) {
                const FileEntry& entry = visible.at(i);
                if (entry.isDir
                    || (entry.kind != EntryKind::Audio && entry.kind != EntryKind::Subtitle))
                    continue;
                const QString stem = entry.stem.toLower();
                QString best;
                for (const QString& videoStem : stems) {
                    if ((stem == videoStem || stem.startsWith(videoStem + QLatin1Char('.')))
                        && videoStem.size() > best.size())
                        best = videoStem;
                }
                if (!best.isEmpty()) {
                    children[best].append(i);
                    consumed[i] = true;
                }
            }
        }

        for (int i = 0; i < visible.size(); ++i) {
            if (consumed.at(i))
                continue;
            const FileEntry& entry = visible.at(i);
            const QString key = entry.stem.toLower();
            const QVector<int> kids = children.value(key);
            if (entry.kind == EntryKind::Video && !kids.isEmpty()) {
                FileRow head;
                head.entry = entry;
                head.isGroup = true;
                head.groupKey = key;
                head.childCount = kids.size();
                head.expanded = !collapsed_.contains(key);
                rows.append(head);
                if (head.expanded) {
                    for (int kid : kids) {
                        FileRow child;
                        child.entry = visible.at(kid);
                        child.isChild = true;
                        child.groupKey = key;
                        child.depth = 1;
                        rows.append(child);
                    }
                }
            } else {
                FileRow row;
                row.entry = entry;
                rows.append(row);
            }
        }
    }

    beginResetModel();
    rows_ = std::move(rows);
    endResetModel();

    emit countChanged();
    emit rowsChanged();
    updateStatusText();
}

void FileListModel::updateStatusText()
{
    QString text;
    if (!errorText_.isEmpty()) {
        text = errorText_;
    } else if (searching_) {
        text = networkMode_ ? tr("正在连接网络位置…") : tr("搜索中…");
    } else if (searchScope_ == QLatin1String("recursive") && !nameQuery_.trimmed().isEmpty()) {
        text = tr("%1 个结果").arg(rows_.size());
        if (truncated_)
            text += QLatin1Char(' ') + tr("（结果已截断）");
    } else {
        text = tr("%1 个项目").arg(rows_.size());
    }
    if (text != statusText_) {
        statusText_ = text;
        emit statusTextChanged();
    }
}

} // namespace cpap::files
