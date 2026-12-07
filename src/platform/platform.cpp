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
    const qreal dpr = screen->devicePixelRatio();

    // 某些平台的 QScreen 返回物理像素，而 QWindow 几何是设备无关像素，
    // 因此工作区需要按 DPR 换算（否则最大化会超出屏幕）。
    if (dpr > 1.0) {
        return QRect(qRound(avail.x() / dpr), qRound(avail.y() / dpr),
                     qRound(avail.width() / dpr), qRound(avail.height() / dpr));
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
