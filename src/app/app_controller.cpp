// SPDX-License-Identifier: LGPL-2.1-or-later
#include "app_controller.h"

#include "cpap/input/input_router.h"
#include "cpap/pipeline/net_file.h"
#include "cpap/player/player_service.h"

#include "platform/platform.h"
#include "remote/remote_cursor.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>

#include <algorithm>
#include <cmath>
#include <QGuiApplication>
#include <QHash>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QStyleHints>
#include <QTimer>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <memory>

namespace cpap {

AppController::AppController(PlayerService* player, InputRouter* router, QObject* parent)
    : QObject(parent), player_(player), router_(router) {
    // 一个配置文件一份配置：放到应用配置目录（老版本的注册表配置首次启动时迁移过来）。
    // 目录位置由平台类给出（Windows: %APPDATA%\cpap\cpAnyPlayer，Android 为应用私有目录）。
    const QString configDir = cpap::platform().configDirectory();
    if (!configDir.isEmpty())
        QDir().mkpath(configDir);
    settings_ = new SettingsStore(configDir + QStringLiteral("/settings.ini"), this);
    settings_->migrateFromLegacyStore();

    ui_ = new ui::UiProperties(settings_, this);
    QObject::connect(ui_, &ui::UiProperties::scaleChanged, this,
                     [this] { emit uiScaleOverrideChanged(); });
    i18n_ = new TranslationManager(settings_, this);
    if (router_) {
        QObject::connect(router_, &InputRouter::actionTriggered, this, [this](int action) {
            handleAction(static_cast<ActionId>(action));
        });
        QObject::connect(router_, &InputRouter::deviceProfileChanged, this, [this] {
            refreshProfile();
        });
        QObject::connect(router_, &InputRouter::deviceUsed, this, [this](int device) {
            const bool keyboardOrPad = device == static_cast<int>(DeviceClass::Keyboard)
                || device == static_cast<int>(DeviceClass::Gamepad);
            if (focusVisible_ != keyboardOrPad) {
                focusVisible_ = keyboardOrPad;
                emit focusVisibleChanged();
            }
        });
        QObject::connect(router_, &InputRouter::activity, this, [this] {
            showControls();
            emit userActivity();
        });
        QObject::connect(router_, &InputRouter::pointerMoved, this,
                         [this](qreal x, qreal y) {
            pointerPos_ = QPointF(x, y);
            emit pointerPosChanged();
        });
    }

    if (player_) {
        QObject::connect(player_, &PlayerService::statusChanged, this, [this] {
            const PlayerStatus st = player_->status();
            if (pendingResumeMs_ > 0 && st.state == PlaybackState::Playing) {
                const int64_t target = pendingResumeMs_;
                pendingResumeMs_ = 0;
                player_->seekTo(target);
                showToast(tr("已从上次位置继续"));
            }
            if (std::abs(st.volume - lastVolume_) > 0.001f) {
                lastVolume_ = st.volume;
                settings_->set(QStringLiteral("audio/volume"), st.volume);
            }
            if (st.muted != lastMuted_) {
                lastMuted_ = st.muted;
                settings_->set(QStringLiteral("audio/muted"), st.muted);
            }
        });

        lastVolume_ = static_cast<float>(settings_->get(QStringLiteral("audio/volume"), 100.0).toDouble());
        lastMuted_ = settings_->get(QStringLiteral("audio/muted"), false).toBool();
        player_->setVolume(lastVolume_);
        player_->setMuted(lastMuted_);
        pushSubtitleOptions();
        applyVideoSettings();
    }

    QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                     this, [this] {
        saveResumePosition();
        // 先停后端，让渲染线程退出后再拆 Qt 的 RHI 上下文
        if (player_) player_->stop();
    });

    if (router_) {
        router_->contexts().push(ContextId::Player);
        router_->contexts().push(controlsVisible_ ? ContextId::PlayerControlsVisible
                                                  : ContextId::PlayerControlsHidden);
    }

    refreshProfile();
}

void AppController::setNativePipeline(bool enabled) {
    nativePipeline_ = enabled;
    // NativePipeline 是唯一后端：视频层由场景纹理承载，可用性跟它一致。
    videoAvailable_ = enabled;
}
void AppController::refreshProfile() {
    emit deviceProfileChanged();
}

bool AppController::hasTouch() const {
    return router_ && router_->profile().hasTouch;
}
bool AppController::hasPointer() const {
    return router_ && router_->profile().hasPointer;
}
bool AppController::hasGamepad() const {
    return router_ && router_->profile().hasGamepad;
}

QString AppController::gamepadKind() const {
    if (!router_) return QStringLiteral("generic");
    switch (router_->profile().gamepadType) {
    case GamepadType::Xbox: return QStringLiteral("xbox");
    case GamepadType::PlayStation: return QStringLiteral("playstation");
    case GamepadType::Nintendo: return QStringLiteral("nintendo");
    default: return QStringLiteral("generic");
    }
}

QString AppController::backendName() const {
    return player_ ? player_->backendName() : QStringLiteral("none");
}

bool AppController::reduceMotion() const {
    // Qt 6.8 未提供跨平台“减少动效”查询；v0.1 恒为 false。
    // 接入后由平台适配器上报，业务层无平台判断（见 doc/09 §9）。
    return false;
}

bool AppController::sidePanelVisible() const {
    return settings_->get(QStringLiteral("ui/sidePanel"), true).toBool();
}

void AppController::setSidePanelVisible(bool visible) {
    if (sidePanelVisible() == visible) return;
    settings_->set(QStringLiteral("ui/sidePanel"), visible);
    emit sidePanelVisibleChanged();
}

QString AppController::dockSide() const {
    // 只启用左右其中一边；非法值一律回落到 right（历史默认）。
    const QString side = settings_->get(QStringLiteral("ui/dockSide"), QStringLiteral("right"))
                             .toString();
    return side == QLatin1String("left") ? side : QStringLiteral("right");
}

void AppController::setDockSide(const QString& side) {
    const QString normalized = side == QLatin1String("left") ? side : QStringLiteral("right");
    const bool stored = settings_->contains(QStringLiteral("ui/dockSide"));
    // 值与默认相同也可能需要落盘（首次迁移时 dockSide() 已经返回默认值）
    if (stored && dockSide() == normalized) return;
    settings_->set(QStringLiteral("ui/dockSide"), normalized);
    emit dockSideChanged();
}

void AppController::setUiScaleOverride(double scale) {
    if (ui_)
        ui_->setScaleOverride(scale);
}

double AppController::uiScaleOverride() const {
    return ui_ ? ui_->scaleOverride() : 0.0;
}

void AppController::applyWindowShape(QObject* windowObject, bool rounded, int radiusLogical) {
    // 平台差异留在 src/platform：用窗口区域裁剪出圆角，外侧真正透明。
    cpap::platform().applyWindowShape(qobject_cast<QWindow*>(windowObject), rounded,
                                      radiusLogical);
}

bool AppController::nativeVideo() const {
    // 原生管线把画面渲染进 Qt 场景纹理，没有平台原生视频窗口。
    return false;
}

bool AppController::windowChromeAvailable() const {
    return cpap::platform().hasDesktopWindowChrome();
}

bool AppController::linearUi() const {
    const QVariant v = QCoreApplication::instance()
                           ? QCoreApplication::instance()->property("cpapLinearUi")
                           : QVariant();
    return v.isValid() && v.toBool();
}

int AppController::hdrUiAutoNits() const {
    // 平台层在创建窗口之前算好（见 WinPlatform::configureGraphics）。
    const QVariant v = QCoreApplication::instance()
                           ? QCoreApplication::instance()->property("cpapSdrWhiteNits")
                           : QVariant();
    const double nits = v.isValid() ? v.toDouble() : 0.0;
    return nits > 1.0 ? int(std::lround(nits)) : 203;
}

QString AppController::hdrUiMode() const {
    const QString mode = settings_->get(QStringLiteral("ui/hdrUiMode"),
                                        QStringLiteral("auto")).toString();
    if (mode == QLatin1String("manual") || mode == QLatin1String("off"))
        return mode;
    return QStringLiteral("auto");
}

void AppController::setHdrUiMode(const QString& mode) {
    const QString normalized = (mode == QLatin1String("manual") || mode == QLatin1String("off"))
                                   ? mode : QStringLiteral("auto");
    if (hdrUiMode() == normalized) return;
    settings_->set(QStringLiteral("ui/hdrUiMode"), normalized);
    emit hdrUiChanged();
}

int AppController::hdrUiNits() const {
    // 手动模式的绝对值：默认取 200nits（比系统 SDR 白点亮，适合 HDR 桌面）。
    const int nits = settings_->get(QStringLiteral("ui/hdrUiNits"), 200).toInt();
    return std::clamp(nits, 80, 600);
}

void AppController::setHdrUiNits(int nits) {
    const int clamped = std::clamp(nits, 80, 600);
    if (hdrUiNits() == clamped && settings_->contains(QStringLiteral("ui/hdrUiNits"))) return;
    settings_->set(QStringLiteral("ui/hdrUiNits"), clamped);
    emit hdrUiChanged();
}

int AppController::hdrUiWhiteNits() const {
    const QString mode = hdrUiMode();
    if (mode == QLatin1String("off"))
        return 80;          // scRGB 基准：sRGB 1.0 = 80nits，等于"不做 HDR 映射"
    if (mode == QLatin1String("manual"))
        return hdrUiNits();
    return hdrUiAutoNits();
}

QString AppController::uiMode() const {
    // 无桌面窗口外壳（Android）时默认使用内嵌面板模式。
    const QString fallback = windowChromeAvailable() ? QStringLiteral("window")
                                                     : QStringLiteral("embedded");
    return settings_->get(QStringLiteral("ui/mode"), fallback).toString();
}

void AppController::setUiMode(const QString& mode) {
    const QString normalized = mode == QStringLiteral("embedded")
        ? QStringLiteral("embedded") : QStringLiteral("window");
    if (uiMode() == normalized) return;
    settings_->set(QStringLiteral("ui/mode"), normalized);
    emit uiModeChanged();
}

bool AppController::embeddedUi() const {
    return uiMode() == QStringLiteral("embedded");
}

int AppController::autohideMs() const {
    return settings_->get(QStringLiteral("ui/autohideMs"), 3000).toInt();
}

void AppController::setAutohideMs(int ms) {
    const int clamped = std::clamp(ms, 500, 30000);
    if (autohideMs() == clamped) return;
    settings_->set(QStringLiteral("ui/autohideMs"), clamped);
    emit autohideMsChanged();
}

void AppController::openUrl(const QUrl& url) {
    if (!player_) return;

    saveResumePosition();
    currentUrl_ = url.toString();

    // 网络协议：把内存里的凭据拼进交给 FFmpeg 的 URL（SMB 由我们自己的读取源处理）。
    QUrl networkPlayUrl = url;
    const std::string rawUrl = url.toString().toStdString();
    if (cpap::net::isNetworkUrl(rawUrl)) {
        const cpap::net::Url parsed = cpap::net::Url::parse(rawUrl);
        if (parsed.valid && parsed.scheme != "smb" && parsed.scheme != "smb1") {
            const cpap::net::Url authed = cpap::net::CredentialStore::instance().withCredentials(parsed);
            networkPlayUrl = QUrl(QString::fromStdString(authed.str(true)));
        }
    }

    const cpap::PlayableTarget playable = cpap::platform().resolvePlayable(networkPlayUrl);
    if (playable.path.isEmpty()) {
        showToast(tr("无法读取该文件（权限或格式）"));
        return;
    }
    if (contentHandle_ >= 0)
        cpap::platform().releasePlayable(contentHandle_);
    contentHandle_ = playable.handle;
    const QString& target = playable.path;

    // 通知 UI 回到播放视图（文件管理器/系统选择器打开文件后要切回去）
    emit mediaOpening();

    const bool remember = settings_->get(QStringLiteral("playback/rememberPosition"), true).toBool();
    pendingResumeMs_ = remember
        ? settings_->get(resumeKey(currentUrl_), 0).toLongLong()
        : 0;

    player_->setVolume(settings_->get(QStringLiteral("audio/volume"), 100.0).toDouble());
    player_->setMuted(settings_->get(QStringLiteral("audio/muted"), false).toBool());
    pushSubtitleOptions();

    qInfo() << "[cpap] open" << url.toString()
            << "backend=" << player_->backendName()
            << "resume=" << pendingResumeMs_;
    const QUrl playUrl = target.contains(QStringLiteral("://"))
        ? QUrl(target) : QUrl::fromLocalFile(target);
    player_->open(playUrl);
    showControls();
}

QString AppController::resumeKey(const QString& url) const {
    const QByteArray hash = QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha1).toHex();
    return QStringLiteral("resume/") + QString::fromLatin1(hash);
}

void AppController::saveResumePosition() {
    if (!player_ || currentUrl_.isEmpty()) return;
    if (!settings_->get(QStringLiteral("playback/rememberPosition"), true).toBool()) return;

    const PlayerStatus st = player_->status();
    if (st.positionMs <= 0) return;

    int64_t position = st.positionMs;
    if (st.durationMs > 0 && position >= st.durationMs - 3000) {
        position = 0; // 已接近结尾，下次从头播放
    }
    settings_->set(resumeKey(currentUrl_),
                   QVariant::fromValue<qlonglong>(static_cast<qlonglong>(position)));
}

void AppController::pushSubtitleOptions() {
    if (!player_) return;
    auto opt = [this](const char* name, const QString& value) {
        player_->setSubtitleOption(QString::fromLatin1(name), value);
    };
    auto str = [this](const char* key, const char* fallback) {
        return settings_->get(QString::fromLatin1(key), QString::fromLatin1(fallback)).toString();
    };
    auto num = [this](const char* key, int fallback) {
        return settings_->get(QString::fromLatin1(key), fallback).toInt();
    };
    auto boolean = [this](const char* key, bool fallback) {
        return settings_->get(QString::fromLatin1(key), fallback).toBool();
    };

    player_->setSubtitleFontSize(num("subtitles/fontSize", 55));
    player_->setSubtitleVisible(boolean("subtitles/visible", true));
    opt("subtitle-render-scale", QString::number(num("subtitles/renderScale", 2.0), 'f', 2));
    opt("font-family", str("subtitles/fontFamily", "sans-serif"));
    opt("primary-color", str("subtitles/primaryColor", "#FFFFFF"));
    opt("outline-color", str("subtitles/outlineColor", "#000000"));
    opt("outline-width", QString::number(num("subtitles/outlineWidth", 2)));
    opt("shadow", QString::number(num("subtitles/shadow", 0)));
    opt("bold", boolean("subtitles/bold", false) ? QStringLiteral("1") : QStringLiteral("0"));
    opt("italic", boolean("subtitles/italic", false) ? QStringLiteral("1") : QStringLiteral("0"));
    opt("alignment", QString::number(num("subtitles/alignment", 2)));
}

QStringList AppController::subtitleFontFamilies() const
{
    // 明文字幕的字体候选：系统已安装字体（Windows 上 libass 走 DirectWrite，能直接用）。
    QStringList families = QFontDatabase::families();
    families.sort(Qt::CaseInsensitive);
    return families;
}

double AppController::renderScale() const
{
    // 超采样倍数：1x = 显示尺寸；2x = 视频缩放与字幕都在双倍分辨率上渲染再缩小。
    // CPAP_RENDER_SCALE 供排查/录制临时覆盖。
    if (qEnvironmentVariableIsSet("CPAP_RENDER_SCALE")) {
        const double env = qEnvironmentVariable("CPAP_RENDER_SCALE").toDouble();
        if (env >= 1.0 && env <= 3.0)
            return env;
    }
    const double scale = settings_->get(QStringLiteral("video/renderScale"), 1.0).toDouble();
    return scale >= 1.0 && scale <= 3.0 ? scale : 1.0;
}

void AppController::applySubtitleStyle(const QVariantMap& style, bool visible) {
    if (style.contains(QStringLiteral("fontFamily")))
        settings_->set(QStringLiteral("subtitles/fontFamily"), style.value(QStringLiteral("fontFamily")));
    if (style.contains(QStringLiteral("fontSize")))
        settings_->set(QStringLiteral("subtitles/fontSize"), style.value(QStringLiteral("fontSize")));
    if (style.contains(QStringLiteral("primaryColor")))
        settings_->set(QStringLiteral("subtitles/primaryColor"), style.value(QStringLiteral("primaryColor")));
    if (style.contains(QStringLiteral("outlineColor")))
        settings_->set(QStringLiteral("subtitles/outlineColor"), style.value(QStringLiteral("outlineColor")));
    if (style.contains(QStringLiteral("outlineWidth")))
        settings_->set(QStringLiteral("subtitles/outlineWidth"), style.value(QStringLiteral("outlineWidth")));
    if (style.contains(QStringLiteral("shadow")))
        settings_->set(QStringLiteral("subtitles/shadow"), style.value(QStringLiteral("shadow")));
    if (style.contains(QStringLiteral("bold")))
        settings_->set(QStringLiteral("subtitles/bold"), style.value(QStringLiteral("bold")));
    if (style.contains(QStringLiteral("italic")))
        settings_->set(QStringLiteral("subtitles/italic"), style.value(QStringLiteral("italic")));
    if (style.contains(QStringLiteral("alignment")))
        settings_->set(QStringLiteral("subtitles/alignment"), style.value(QStringLiteral("alignment")));
    if (style.contains(QStringLiteral("renderScale")))
        settings_->set(QStringLiteral("subtitles/renderScale"), style.value(QStringLiteral("renderScale")));
    settings_->set(QStringLiteral("subtitles/visible"), visible);
    settings_->sync();
    pushSubtitleOptions();
}

void AppController::setVideoOption(const QString& name, const QString& value) {
    if (player_) player_->setVideoOption(name, value);
}

QRect AppController::workArea(QObject* windowObject) const {
    // 屏幕工作区的取值（含 DPR 换算的平台差异）由平台类负责。
    return cpap::platform().workArea(qobject_cast<QWindow*>(windowObject));
}

void AppController::setWindowGeometry(QObject* windowObject, int x, int y, int width,
                                      int height) {
    auto* window = qobject_cast<QWindow*>(windowObject);
    if (!window)
        return;
    // 一次 setGeometry = 一次平台调用（Windows 上是单条 SetWindowPos），
    // 位置与尺寸同时生效，中间不会出现「只改了位置」的那一帧。
    window->setGeometry(x, y, qMax(1, width), qMax(1, height));
}

namespace {

/// 待提交的窗口几何（按窗口记录；同一帧内只保留最后一次请求）
struct PendingWindowGeometry {
    QRect rect;
    bool armed = false;
};

QHash<QWindow*, PendingWindowGeometry>& pendingGeometries() {
    static QHash<QWindow*, PendingWindowGeometry> map;
    return map;
}

} // namespace

void AppController::requestWindowGeometry(QObject* windowObject, int x, int y, int width,
                                         int height) {
    auto* quick = qobject_cast<QQuickWindow*>(windowObject);
    if (!quick) {
        setWindowGeometry(windowObject, x, y, width, height);
        return;
    }

    auto& pending = pendingGeometries()[quick];
    pending.rect = QRect(x, y, qMax(1, width), qMax(1, height));

    // 窗口不可见/不自持渲染时没有帧边界可等，直接生效，避免几何被无限期挂起。
    if (pending.armed || !quick->isVisible() || !quick->isExposed()) {
        flushWindowGeometry(windowObject);
        return;
    }

    pending.armed = true;
    auto connection = std::make_shared<QMetaObject::Connection>();
    *connection = QObject::connect(quick, &QQuickWindow::afterAnimating, quick,
                                   [quick, connection]() {
                                       QObject::disconnect(*connection);
                                       auto it = pendingGeometries().find(quick);
                                       if (it == pendingGeometries().end())
                                           return;
                                       const QRect rect = it->rect;
                                       it->armed = false;
                                       it->rect = QRect();
                                       // 可能已被 flushWindowGeometry 提前提交（rect 已清空），
                                       // 此时绝不能拿空矩形去 setGeometry（那是 0×0 的窗口）。
                                       if (rect.isValid())
                                           quick->setGeometry(rect);
                                   },
                                   Qt::DirectConnection);
    // 几何变化本身不一定触发重绘；显式要一帧，afterAnimating 才会到达。
    quick->requestUpdate();
}

void AppController::flushWindowGeometry(QObject* windowObject) {
    auto* window = qobject_cast<QWindow*>(windowObject);
    if (!window)
        return;
    auto it = pendingGeometries().find(window);
    if (it == pendingGeometries().end())
        return;
    if (it->armed) {
        // 已挂起的连接会在下一次 afterAnimating 里发现 rect 为空、什么都不做。
        it->armed = false;
    }
    const QRect rect = it->rect;
    it->rect = QRect();
    if (rect.isValid())
        window->setGeometry(rect);
}

QVariantList AppController::actionCatalog() const {
    struct Entry {
        ActionId id;
        const char* group;
        const char* name;
        const char* keys;
    };
    static const Entry table[] = {
        {ActionId::AppOpen, "应用", "打开文件", "Ctrl+O"},
        {ActionId::AppOpenUrl, "应用", "打开地址", "Ctrl+U"},
        {ActionId::AppSettings, "应用", "选项", "Ctrl+,"},
        {ActionId::AppFullscreen, "应用", "全屏", "F11 / F / Alt+Enter / 双击画面"},
        {ActionId::AppQuit, "应用", "退出", "Ctrl+Q / Alt+F4"},

        {ActionId::PlaybackToggle, "播放", "播放 / 暂停", "Space / K / 左键单击"},
        {ActionId::PlaybackStop, "播放", "停止", ""},
        {ActionId::PlaybackSeekBackSmall, "播放", "后退 5 秒", "Left"},
        {ActionId::PlaybackSeekFwdSmall, "播放", "前进 5 秒", "Right"},
        {ActionId::PlaybackSeekBackLarge, "播放", "后退 30 秒", "Ctrl+Left"},
        {ActionId::PlaybackSeekFwdLarge, "播放", "前进 30 秒", "Ctrl+Right"},
        {ActionId::PlaybackVolumeUp, "播放", "音量 +5%", "Up / WheelUp"},
        {ActionId::PlaybackVolumeDown, "播放", "音量 −5%", "Down / WheelDown"},
        {ActionId::PlaybackMute, "播放", "静音", "M"},
        {ActionId::PlaybackSpeedUp, "播放", "加快 0.25x", "]"},
        {ActionId::PlaybackSpeedDown, "播放", "减慢 0.25x", "["},

        {ActionId::TrackNextAudio, "轨道", "下一音频轨道", "B"},
        {ActionId::TrackNextSubtitle, "轨道", "下一字幕轨道", "V"},
        {ActionId::TrackToggleSubtitle, "轨道", "显示 / 隐藏字幕", "C"},

        {ActionId::UiContextMenu, "界面", "上下文菜单", "右键 / Shift+F10 / 触摸长按 / 手柄 Y"},
        {ActionId::UiToggleControls, "界面", "显示 / 隐藏控制条", "手柄 West"},
        {ActionId::UiBack, "界面", "返回", "Esc / 手柄 B"},
        {ActionId::UiConfirm, "界面", "确认", "Enter / 手柄 A"},
        {ActionId::UiFocusNext, "界面", "焦点下一个", "Tab / 手柄十字键"},
        {ActionId::UiFocusPrev, "界面", "焦点上一个", "Shift+Tab / 手柄十字键"},
    };

    QVariantList result;
    for (const auto& e : table) {
        QVariantMap item;
        item.insert(QStringLiteral("id"), static_cast<int>(e.id));
        item.insert(QStringLiteral("action"), QString::fromLatin1(toString(e.id)));
        item.insert(QStringLiteral("group"), QString::fromUtf8(e.group));
        item.insert(QStringLiteral("name"), QString::fromUtf8(e.name));
        item.insert(QStringLiteral("keys"), QString::fromUtf8(e.keys));
        result.append(item);
    }
    return result;
}

void AppController::applyVideoSettings() {
    if (!player_) return;

    auto str = [this](const char* key, const char* fallback) {
        return settings_->get(QString::fromLatin1(key), QString::fromLatin1(fallback)).toString();
    };
    auto num = [this](const char* key, double fallback) {
        return settings_->get(QString::fromLatin1(key), fallback).toDouble();
    };
    auto flag = [this](const char* key, bool fallback) {
        return settings_->get(QString::fromLatin1(key), fallback).toBool();
    };

    player_->setVideoOption(QStringLiteral("scale"), str("video/scale", "ewa_lanczossharp"));
    // 渲染分辨率倍数：1 = 显示尺寸，2 = 2x 超采样（视频缩放与字幕都更锐利，代价是 GPU 填充率）。
    player_->setVideoOption(QStringLiteral("render-scale"),
                            QString::number(num("video/renderScale", 1.0), 'f', 2));
    // 硬件解码：默认 auto-safe。部分显卡/编码（如 AV1、部分 HEVC Profile）会退回软解，
    // 此时 CPU 占用会明显升高，可在选项 → 输出 → 硬件解码 里手动指定或关闭。
    player_->setVideoOption(QStringLiteral("hwdec"), str("video/hwdec", "auto-safe"));
    player_->setVideoOption(QStringLiteral("dscale"), str("video/dscale", "hermite"));
    player_->setVideoOption(QStringLiteral("cscale"), str("video/cscale", "bilinear"));
    player_->setVideoOption(QStringLiteral("scale-antiring"),
                            QString::number(num("video/antiring", 0.6), 'f', 2));
    player_->setVideoOption(QStringLiteral("cscale-antiring"),
                            QString::number(num("video/antiring", 0.6), 'f', 2));
    player_->setVideoOption(QStringLiteral("correct-downscaling"),
                            flag("video/correctDownscaling", true) ? "yes" : "no");
    player_->setVideoOption(QStringLiteral("linear-downscaling"),
                            flag("video/linearDownscaling", true) ? "yes" : "no");
    player_->setVideoOption(QStringLiteral("sigmoid-upscaling"),
                            flag("video/sigmoidUpscaling", true) ? "yes" : "no");
    player_->setVideoOption(QStringLiteral("sharpen"),
                            QString::number(num("video/sharpen", 0.2), 'f', 2));
    player_->setVideoOption(QStringLiteral("deband"),
                            flag("video/deband", true) ? "yes" : "no");
    player_->setVideoOption(QStringLiteral("deband-iterations"),
                            QString::number(static_cast<int>(num("video/debandIterations", 2))));
    player_->setVideoOption(QStringLiteral("deband-threshold"),
                            QString::number(static_cast<int>(num("video/debandThreshold", 32))));
    player_->setVideoOption(QStringLiteral("deband-grain"),
                            QString::number(num("video/debandGrain", 0.0), 'f', 3));
    player_->setVideoOption(QStringLiteral("gamma"),
                            QString::number(num("video/gamma", 0.0), 'f', 1));
    player_->setVideoOption(QStringLiteral("contrast"),
                            QString::number(num("video/contrast", 0.0), 'f', 1));
    player_->setVideoOption(QStringLiteral("brightness"),
                            QString::number(num("video/brightness", 0.0), 'f', 1));
    player_->setVideoOption(QStringLiteral("saturation"),
                            QString::number(num("video/saturation", 0.0), 'f', 1));
    player_->setVideoOption(QStringLiteral("hue"),
                            QString::number(num("video/hue", 0.0), 'f', 1));
    player_->setVideoOption(QStringLiteral("target-trc"), str("video/targetTrc", "auto"));
    player_->setVideoOption(QStringLiteral("tone-mapping"), str("video/toneMapping", "bt.2390"));
    player_->setVideoOption(QStringLiteral("dither"), str("video/dither", "fruit"));
    const bool interpolation = flag("video/interpolation", false);
    player_->setVideoOption(QStringLiteral("interpolation"), interpolation ? "yes" : "no");
    player_->setVideoOption(QStringLiteral("tscale"),
                            interpolation ? "oversample" : "oversample");
    player_->setVideoOption(QStringLiteral("deinterlace"),
                            flag("video/deinterlace", true) ? "auto" : "no");
    settings_->sync();
}

void AppController::requestScreen(const QString& name) {
    setScreen(name);
}

void AppController::setScreen(const QString& name) {
    if (screen_ == name) return;
    screen_ = name;
    if (router_) {
        if (name == QStringLiteral("player")) {
            router_->contexts().push(ContextId::Player);
            router_->contexts().push(controlsVisible_ ? ContextId::PlayerControlsVisible
                                                      : ContextId::PlayerControlsHidden);
        } else {
            router_->contexts().pop(ContextId::PlayerControlsVisible);
            router_->contexts().pop(ContextId::PlayerControlsHidden);
            router_->contexts().pop(ContextId::Player);
        }
    }
    emit screenChanged();
}

void AppController::toggleFullscreen() {
    setFullscreenInternal(!fullscreen_);
}

void AppController::exitFullscreen() {
    setFullscreenInternal(false);
}

void AppController::setFullscreenInternal(bool value) {
    if (fullscreen_ == value) return;
    fullscreen_ = value;
    emit fullscreenChanged();
}

void AppController::toggleControls() {
    setControlsVisible(!controlsVisible_);
}

void AppController::showControls() {
    if (!controlsVisible_) setControlsVisible(true);
}

void AppController::setControlsVisible(bool visible) {
    if (controlsVisible_ == visible) return;
    controlsVisible_ = visible;
    if (router_) {
        if (visible) {
            router_->contexts().pop(ContextId::PlayerControlsHidden);
            router_->contexts().push(ContextId::PlayerControlsVisible);
        } else {
            router_->contexts().pop(ContextId::PlayerControlsVisible);
            router_->contexts().push(ContextId::PlayerControlsHidden);
        }
    }
    emit controlsVisibleChanged();
}

void AppController::openContextMenu() {
    if (contextMenuOpen_) return;
    contextMenuOpen_ = true;
    if (router_) router_->contexts().push(ContextId::Dialog);
    emit contextMenuOpenChanged();
}

void AppController::closeContextMenu() {
    if (!contextMenuOpen_) return;
    contextMenuOpen_ = false;
    if (router_) router_->contexts().pop(ContextId::Dialog);
    emit contextMenuOpenChanged();
}

void AppController::showToast(const QString& text) {
    toast_ = text;
    emit toastChanged();
    QTimer::singleShot(2000, this, [this, text] {
        if (toast_ == text) {
            toast_.clear();
            emit toastChanged();
        }
    });
}

void AppController::setTextInputActive(bool active) {
    if (!router_) return;
    if (active) {
        router_->contexts().push(ContextId::TextInput);
    } else {
        router_->contexts().pop(ContextId::TextInput);
    }
}

void AppController::setDialogOpen(bool open) {
    if (dialogOpen_ != open) {
        dialogOpen_ = open;
        emit dialogOpenChanged();
    }
    if (!router_) return;
    if (open) {
        router_->contexts().push(ContextId::Dialog);
    } else {
        router_->contexts().pop(ContextId::Dialog);
    }
}

void AppController::quit() {
    if (contentHandle_ >= 0) {
        cpap::platform().releasePlayable(contentHandle_);
        contentHandle_ = -1;
    }
    QCoreApplication::quit();
}

void AppController::requestOpenFile() {
    // Android: 使用系统 SAF 选择器，避免 scoped storage 下无法访问文件
    if (cpap::platform().openSystemFilePicker()) return;
    emit openFileRequested();
}

void AppController::requestOpenUrl() {
    emit openUrlRequested();
}

void AppController::requestOptions() {
    emit optionsRequested(0);
}

void AppController::requestOptionsAt(int page) {
    emit optionsRequested(page);
}

void AppController::updateVideoSurfaceSize(int width, int height) {
    if (player_) player_->setSurfaceSize(width, height);
}

void AppController::setResizeAspectLock(QObject* windowObject, bool enabled, double aspect,
                                        int extraWidth, int extraHeight) {
    // 平台差异留在 src/platform：这里只做类型转换。
    cpap::platform().setWindowResizeAspect(qobject_cast<QWindow*>(windowObject), enabled, aspect,
                                           extraWidth, extraHeight);
}

QVariantMap AppController::standardLocations() const {
    // 常用位置（主目录/桌面/下载/视频/音乐/图片）由平台类枚举：
    // 各平台语义不同（Android 走 scoped storage），上层不关心。
    return cpap::platform().standardLocations();
}

QStringList AppController::localRoots() const {
    return cpap::platform().storageRoots();
}

QVariantList AppController::hwdecValues() const {
    // 「自动」两种模式 + 平台首选硬件解码器 + 关闭。
    // 平台名字（d3d11va / mediacodec / vaapi）由平台类给出，QML 不写死。
    QVariantList out{QStringLiteral("auto-safe"), QStringLiteral("auto-copy-safe")};
    const QString name = cpap::platform().hardwareDecoderName();
    if (!name.isEmpty())
        out.append(name);
    out.append(QStringLiteral("no"));
    return out;
}

QVariantList AppController::hwdecLabels() const {
    QVariantList out{tr("自动（推荐）"), tr("自动 + 回拷（部分显卡更稳）")};
    const QString label = cpap::platform().hardwareDecoderLabel();
    if (!label.isEmpty())
        out.append(label);
    out.append(tr("关闭（纯软件解码，CPU 最高）"));
    return out;
}

bool AppController::pathIsDir(const QString& path) const {
    return !path.isEmpty() && QFileInfo(path).isDir();
}

bool AppController::pathExists(const QString& path) const {
    return !path.isEmpty() && QFileInfo::exists(path);
}

QString AppController::parentPath(const QString& path) const {
    QDir dir(path);
    if (!dir.exists())
        dir = QDir(QFileInfo(path).absolutePath());
    if (dir.cdUp())
        return dir.absolutePath();
    return dir.absolutePath();
}

QString AppController::normalizeSharePath(const QString& path) const {
    // 自带网络客户端处理 scheme://（不再翻译成系统 UNC / 挂载点）。
    if (cpap::net::isNetworkUrl(path.toStdString()))
        return path;
    // 平台差异（smb:// → UNC）留在 src/platform。
    return cpap::platform().normalizeNetworkPath(path);
}

bool AppController::isNetworkPath(const QString& path) const {
    return cpap::net::isNetworkUrl(path.toStdString());
}

bool AppController::setNetworkCredentials(const QString& url, const QString& user,
                                          const QString& password, const QString& domain) {
    std::string error;
    const cpap::net::Url parsed =
        cpap::net::Url::parse(url.toStdString(), &error);
    if (!parsed.valid)
        return false;
    cpap::net::Credentials credentials;
    credentials.user = user.toStdString();
    credentials.password = password.toStdString();
    credentials.domain = domain.toStdString();
    cpap::net::CredentialStore::instance().set(parsed.hostKey(), credentials);
    return true;
}

void AppController::clearNetworkCredentials(const QString& url) {
    std::string error;
    const cpap::net::Url parsed =
        cpap::net::Url::parse(url.toStdString(), &error);
    if (parsed.valid)
        cpap::net::CredentialStore::instance().remove(parsed.hostKey());
}

QUrl AppController::pathToUrl(const QString& path) const {
    if (path.isEmpty())
        return {};
    // scheme://：网络位置原样交给播放/浏览管线。
    static const QRegularExpression scheme(
        QStringLiteral("^[A-Za-z][A-Za-z0-9+.-]*://"));
    if (scheme.match(path).hasMatch())
        return QUrl(path, QUrl::TolerantMode);
    return QUrl::fromLocalFile(QDir::fromNativeSeparators(path));
}

QString AppController::localPath(const QUrl& url) const {
    // 系统文件对话框返回 file: URL；本地路径直接返回。
    if (url.isLocalFile())
        return QDir::fromNativeSeparators(url.toLocalFile());
    const QString s = url.toString();
    return s.startsWith(QStringLiteral("file:")) ? QDir::fromNativeSeparators(url.toLocalFile()) : s;
}

bool AppController::triggerActionByName(const QString& action, QPointF scenePos) {
    pointerPos_ = scenePos;
    emit pointerPosChanged();
    qInfo() << "[cpap] component action" << action << scenePos;

    for (int i = 0; i <= static_cast<int>(ActionId::UiFocusDown); ++i) {
        const auto id = static_cast<ActionId>(i);
        if (action == QString::fromLatin1(toString(id))) {
            handleAction(id);
            return true;
        }
    }
    qWarning() << "[cpap] unknown component action" << action;
    return false;
}

void AppController::triggerAction(const QString& action, QPointF scenePos) {
    triggerActionByName(action, scenePos);
}

QObject* AppController::remoteCursorFor(QObject* window) {
    if (!window) return nullptr;
    auto it = cursorModels_.constFind(window);
    if (it != cursorModels_.constEnd())
        return it.value();

    auto* model = new RemoteCursorModel(this);
    cursorModels_.insert(window, model);
    QObject::connect(window, &QObject::destroyed, this, [this, window] {
        if (QObject* removed = cursorModels_.take(window))
            removed->deleteLater();
    });
    return model;
}

void AppController::setRemoteControlled(bool value) {
    if (remoteControlled_ == value) return;
    remoteControlled_ = value;
    emit remoteControlledChanged();
    showToast(value ? tr("远程控制中，长按 ESC 强制解锁") : tr("已解除远程控制"));
}

void AppController::back() {
    if (contextMenuOpen_) {
        closeContextMenu();
        return;
    }
    if (router_ && router_->contexts().contains(ContextId::TextInput)) {
        router_->contexts().pop(ContextId::TextInput);
        return;
    }
    if (fullscreen_) {
        exitFullscreen();
        return;
    }
    // 其余情况交给 UI：单窗口里「返回」= 从设置/文件视图回到播放器
    emit backRequested();
}

void AppController::handleAction(ActionId action) {
    if (!player_) return;

    PlayerStatus status = player_->status();
    const int seekSmall = std::max(1000, settings_->get(QStringLiteral("playback/seekSmall"), 5000).toInt());
    const int seekLarge = std::max(5000, settings_->get(QStringLiteral("playback/seekLarge"), 30000).toInt());
    const int volumeStep = std::clamp(settings_->get(QStringLiteral("playback/volumeStep"), 5).toInt(), 1, 50);

    switch (action) {
    case ActionId::AppQuit:
        quit();
        break;
    case ActionId::AppOpen:
        emit openFileRequested();
        break;
    case ActionId::AppOpenUrl:
        emit openUrlRequested();
        break;
    case ActionId::AppSettings:
        requestOptions();
        break;
    case ActionId::AppAbout:
        setScreen(QStringLiteral("about"));
        break;
    case ActionId::AppFullscreen:
        toggleFullscreen();
        break;

    case ActionId::PlaybackToggle:
        player_->togglePause();
        showControls();
        break;
    case ActionId::PlaybackStop:
        saveResumePosition();
        player_->stop();
        currentUrl_.clear();
        break;
    case ActionId::PlaybackSeekBackSmall:
        player_->seekBy(-seekSmall);
        showToast(tr("−%1 秒").arg(seekSmall / 1000));
        break;
    case ActionId::PlaybackSeekFwdSmall:
        player_->seekBy(seekSmall);
        showToast(tr("+%1 秒").arg(seekSmall / 1000));
        break;
    case ActionId::PlaybackSeekBackLarge:
        player_->seekBy(-seekLarge);
        showToast(tr("−%1 秒").arg(seekLarge / 1000));
        break;
    case ActionId::PlaybackSeekFwdLarge:
        player_->seekBy(seekLarge);
        showToast(tr("+%1 秒").arg(seekLarge / 1000));
        break;
    case ActionId::PlaybackVolumeUp: {
        const float target = std::min(100.0f, status.volume + static_cast<float>(volumeStep));
        player_->setVolume(target);
        showToast(tr("音量 %1%").arg(static_cast<int>(target)));
        break;
    }
    case ActionId::PlaybackVolumeDown: {
        const float target = std::max(0.0f, status.volume - static_cast<float>(volumeStep));
        player_->setVolume(target);
        showToast(tr("音量 %1%").arg(static_cast<int>(target)));
        break;
    }
    case ActionId::PlaybackMute:
        player_->setMuted(!status.muted);
        showToast(status.muted ? tr("已取消静音") : tr("已静音"));
        break;
    case ActionId::PlaybackSpeedUp:
        player_->setSpeed(std::min(4.0, status.speed + 0.25));
        showToast(tr("速度 %1x").arg(player_->speed(), 0, 'f', 2));
        break;
    case ActionId::PlaybackSpeedDown:
        player_->setSpeed(std::max(0.25, status.speed - 0.25));
        showToast(tr("速度 %1x").arg(player_->speed(), 0, 'f', 2));
        break;

    case ActionId::TrackNextAudio:
        player_->cycleAudioTrack();
        break;
    case ActionId::TrackNextSubtitle:
        player_->cycleSubtitleTrack();
        break;
    case ActionId::TrackToggleSubtitle:
        player_->toggleSubtitle();
        break;

    case ActionId::UiBack:
        back();
        break;
    case ActionId::UiConfirm:
        emit confirmRequested();
        break;
    case ActionId::UiToggleControls:
        toggleControls();
        break;
    case ActionId::UiContextMenu:
        openContextMenu();
        break;
    case ActionId::UiFocusNext:
        emit focusMoveRequested(1);
        break;
    case ActionId::UiFocusPrev:
        emit focusMoveRequested(-1);
        break;
    case ActionId::UiFocusUp:
        emit focusMoveRequested(-1);
        break;
    case ActionId::UiFocusDown:
        emit focusMoveRequested(1);
        break;
    case ActionId::None:
        break;
    }
}

} // namespace cpap
