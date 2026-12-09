// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 平台类：所有平台共用的默认实现。
// 这里不出现任何平台宏 —— 平台差异全部在 `src/platform/<os>/`。
#include "platform.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QWindow>

#include <algorithm>

namespace cpap {

Platform& platform() {
    // 函数内静态：首次使用时创建，之后复用；析构顺序由 C++ 保证。
    static const std::unique_ptr<Platform> instance = createPlatform();
    return *instance;
}

QRect Platform::workArea(QWindow* window) const {
    if (!window || !window->screen())
        return {};

    const QScreen* screen = window->screen();
    const QRect avail = screen->availableGeometry();

    // QScreen 返回物理像素，窗口几何是设备无关像素 → 要按「窗口 DPR」换算。
    // 但 `QT_SCALE_FACTOR`（--ui-scale 调试开关）会让屏幕几何只用该倍率换算，
    // 而窗口 DPR 还含系统倍率；两者必须相除才是窗口坐标空间里的倍率。
    qreal scale = screen->devicePixelRatio();
    const qreal override = qEnvironmentVariable("QT_SCALE_FACTOR").toDouble();
    if (override > 0.0001)
        scale /= override;
    if (scale <= 0.0001)
        scale = 1.0;

    if (!qFuzzyCompare(scale, 1.0)) {
        return QRect(qRound(avail.x() / scale), qRound(avail.y() / scale),
                     qRound(avail.width() / scale), qRound(avail.height() / scale));
    }
    return avail;
}

PlayableTarget Platform::resolvePlayable(const QUrl& url) const {
    PlayableTarget target;
    if (url.isLocalFile())
        target.path = url.toLocalFile();
    else
        target.path = url.toString();
    return target;
}

QVariantMap Platform::standardLocations() const {
    QVariantMap out;
    const auto add = [&out](const QString& key, QStandardPaths::StandardLocation loc) {
        const QStringList dirs = QStandardPaths::standardLocations(loc);
        if (!dirs.isEmpty() && QDir(dirs.first()).exists())
            out.insert(key, dirs.first());
    };
    add(QStringLiteral("home"), QStandardPaths::HomeLocation);
    add(QStringLiteral("desktop"), QStandardPaths::DesktopLocation);
    add(QStringLiteral("downloads"), QStandardPaths::DownloadLocation);
    add(QStringLiteral("videos"), QStandardPaths::MoviesLocation);
    add(QStringLiteral("music"), QStandardPaths::MusicLocation);
    add(QStringLiteral("pictures"), QStandardPaths::PicturesLocation);
    return out;
}

QStringList Platform::storageRoots() const {
    QStringList roots;
    const auto infos = QStorageInfo::mountedVolumes();
    for (const QStorageInfo& info : infos) {
        if (!info.isValid() || !info.isReady())
            continue;
        const QString root = info.rootPath();
        if (root.isEmpty() || roots.contains(root))
            continue;
        roots.append(root);
    }
    std::sort(roots.begin(), roots.end());
    return roots;
}

QVariantList Platform::storageVolumes() const {
    QVariantList out;
    const auto infos = QStorageInfo::mountedVolumes();
    for (const QStorageInfo& info : infos) {
        if (!info.isValid() || !info.isReady())
            continue;
        const QString root = info.rootPath();
        if (root.isEmpty())
            continue;
        bool known = false;
        for (const QVariant& existing : out) {
            if (existing.toMap().value(QStringLiteral("path")).toString() == root) {
                known = true;
                break;
            }
        }
        if (known)
            continue;
        QVariantMap entry;
        entry.insert(QStringLiteral("path"), root);
        entry.insert(QStringLiteral("label"), info.displayName());
        entry.insert(QStringLiteral("total"), info.bytesTotal());
        entry.insert(QStringLiteral("free"), info.bytesAvailable());
        out.append(entry);
    }
    std::sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
        return a.toMap().value(QStringLiteral("path")).toString()
               < b.toMap().value(QStringLiteral("path")).toString();
    });
    return out;
}

QString Platform::configDirectory() const {
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
}

QString Platform::logDirectory() const {
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (dir.isEmpty())
        dir = QDir::tempPath() + QStringLiteral("/cpAnyPlayer");
    dir += QStringLiteral("/logs");
    QDir().mkpath(dir);
    return dir;
}

QVariantMap Platform::legacySettings() const {
    // 老版本用 QSettings 默认位置（Windows 是注册表 HKCU\Software\cpap\cpAnyPlayer，
    // 其他平台是各自的本地配置文件）。读取方式由 Qt 负责，这里只负责「在哪」。
    QSettings legacy(QSettings::NativeFormat, QSettings::UserScope,
                     QStringLiteral("cpap"), QStringLiteral("cpAnyPlayer"));
    QVariantMap out;
    const QStringList keys = legacy.allKeys();
    for (const QString& key : keys)
        out.insert(key, legacy.value(key));
    return out;
}

} // namespace cpap
