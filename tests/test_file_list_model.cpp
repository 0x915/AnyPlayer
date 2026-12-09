// SPDX-License-Identifier: LGPL-2.1-or-later
// 文件管理器薄模型的行为测试：
//   · 按主干把字幕/音轨折叠到视频组（可展开/收起）
//   · 目录优先 + 元数据排序
//   · 本层过滤与递归搜索
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

#include "file_list_model.h"

using namespace cpap::files;

namespace {

void touch(const QString& path, qint64 size = 1)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.resize(size));
}

} // namespace

class FileListModelTest : public QObject {
    Q_OBJECT

private slots:
    void groupingCollapsesSidecars();
    void groupingUsesLongestVideoStem();
    void sortingKeepsDirectoriesFirst();
    void sortingBySizeUsesMetadata();
    void recursiveSearchFindsNestedFiles();
    void filterHidesNonMedia();
};

void FileListModelTest::groupingCollapsesSidecars()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    touch(dir.filePath(QStringLiteral("movie.mkv")));
    touch(dir.filePath(QStringLiteral("movie.chs.srt")));
    touch(dir.filePath(QStringLiteral("movie.5.1.ac3")));
    touch(dir.filePath(QStringLiteral("other.mp4")));

    FileListModel model;
    model.setDirectory(dir.path());

    QCOMPARE(model.rowCount(), 4);   // movie 组头 + 2 个子项 + other
    QCOMPARE(model.data(model.index(0), FileListModel::NameRole).toString(),
             QStringLiteral("movie.mkv"));
    QVERIFY(model.data(model.index(0), FileListModel::IsGroupRole).toBool());
    QCOMPARE(model.data(model.index(0), FileListModel::ChildCountRole).toInt(), 2);
    QCOMPARE(model.data(model.index(1), FileListModel::DepthRole).toInt(), 1);
    QVERIFY(model.data(model.index(1), FileListModel::IsChildRole).toBool());

    model.toggleGroup(QStringLiteral("movie"));
    QCOMPARE(model.rowCount(), 2);   // 组头 + other（子项收起）
    QVERIFY(!model.data(model.index(0), FileListModel::ExpandedRole).toBool());

    model.setAllGroupsExpanded(true);
    QCOMPARE(model.rowCount(), 4);
}

void FileListModelTest::groupingUsesLongestVideoStem()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    touch(dir.filePath(QStringLiteral("show.mkv")));
    touch(dir.filePath(QStringLiteral("show.cd1.mkv")));
    touch(dir.filePath(QStringLiteral("show.cd1.srt")));

    FileListModel model;
    model.setDirectory(dir.path());

    // show.cd1.srt 应归到 show.cd1.mkv（更长的视频主干），而不是 show.mkv。
    QCOMPARE(model.rowCount(), 3);
    bool found = false;
    for (int i = 0; i < model.rowCount(); ++i) {
        if (model.data(model.index(i), FileListModel::NameRole).toString()
            == QStringLiteral("show.cd1.mkv")) {
            found = model.data(model.index(i), FileListModel::IsGroupRole).toBool()
                    && model.data(model.index(i), FileListModel::ChildCountRole).toInt() == 1;
        }
    }
    QVERIFY(found);
}

void FileListModelTest::sortingKeepsDirectoriesFirst()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    touch(dir.filePath(QStringLiteral("b.mkv")));
    touch(dir.filePath(QStringLiteral("a.mkv")));
    QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("zzz")));

    FileListModel model;
    model.setDirectory(dir.path());
    model.setSortField(QStringLiteral("name"));
    model.setSortDescending(true);

    QCOMPARE(model.rowCount(), 3);
    QVERIFY(model.isDirAt(0));   // 降序时目录仍在最前
    QCOMPARE(model.data(model.index(1), FileListModel::NameRole).toString(),
             QStringLiteral("b.mkv"));
    QCOMPARE(model.data(model.index(2), FileListModel::NameRole).toString(),
             QStringLiteral("a.mkv"));
}

void FileListModelTest::sortingBySizeUsesMetadata()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    touch(dir.filePath(QStringLiteral("small.mkv")), 16);
    touch(dir.filePath(QStringLiteral("big.mkv")), 4096);

    FileListModel model;
    model.setDirectory(dir.path());
    model.setSortField(QStringLiteral("size"));
    model.setSortDescending(true);

    QCOMPARE(model.rowCount(), 2);
    QCOMPARE(model.data(model.index(0), FileListModel::NameRole).toString(),
             QStringLiteral("big.mkv"));
    QVERIFY(!model.data(model.index(0), FileListModel::SizeTextRole).toString().isEmpty());
}

void FileListModelTest::recursiveSearchFindsNestedFiles()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    touch(dir.filePath(QStringLiteral("nested/clip.mkv")));
    touch(dir.filePath(QStringLiteral("nested/.hidden/ignored.mkv")));

    FileListModel model;
    model.setDirectory(dir.path());
    model.setSearchScope(QStringLiteral("recursive"));
    model.setNameQuery(QStringLiteral("clip"));

    // 起搜索前会先保留当前目录列表，因此要等到结果落定（路径变成嵌套文件）。
    QTRY_VERIFY(!model.searching() && model.rowCount() == 1
                && QDir::fromNativeSeparators(model.pathAt(0))
                       .endsWith(QStringLiteral("nested/clip.mkv")));
}

void FileListModelTest::filterHidesNonMedia()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    touch(dir.filePath(QStringLiteral("movie.mkv")));
    touch(dir.filePath(QStringLiteral("notes.txt")));

    FileListModel model;
    model.setFilterMode(QStringLiteral("media+sub"));
    model.setDirectory(dir.path());

    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.data(model.index(0), FileListModel::NameRole).toString(),
             QStringLiteral("movie.mkv"));

    model.setFilterMode(QStringLiteral("all"));
    QCOMPARE(model.rowCount(), 2);
}

QTEST_MAIN(FileListModelTest)
#include "test_file_list_model.moc"
