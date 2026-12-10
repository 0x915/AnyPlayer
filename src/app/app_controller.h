// SPDX-License-Identifier: LGPL-2.1-or-later
// 应用控制器：把动作、屏幕状态、设备能力暴露给 QML。
// 业务代码，不含平台判断。
#pragma once

#include "cpap/input/action.h"

#include <QHash>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QUrl>

#include "cpap/player/player_service.h"
#include "settings_store.h"
#include "translation_manager.h"
#include "ui_properties.h"

namespace cpap {

class InputRouter;

class AppController : public QObject {
    Q_OBJECT
    Q_PROPERTY(cpap::PlayerService* player READ player CONSTANT)
    Q_PROPERTY(QString screen READ screen NOTIFY screenChanged)
    Q_PROPERTY(bool fullscreen READ fullscreen NOTIFY fullscreenChanged)
    Q_PROPERTY(bool controlsVisible READ controlsVisible NOTIFY controlsVisibleChanged)
    Q_PROPERTY(bool focusVisible READ focusVisible NOTIFY focusVisibleChanged)
    Q_PROPERTY(bool contextMenuOpen READ contextMenuOpen NOTIFY contextMenuOpenChanged)
    Q_PROPERTY(bool dialogOpen READ dialogOpen NOTIFY dialogOpenChanged)
    Q_PROPERTY(bool hasTouch READ hasTouch NOTIFY deviceProfileChanged)
    Q_PROPERTY(bool hasPointer READ hasPointer NOTIFY deviceProfileChanged)
    Q_PROPERTY(bool hasGamepad READ hasGamepad NOTIFY deviceProfileChanged)
    Q_PROPERTY(QString gamepadKind READ gamepadKind NOTIFY deviceProfileChanged)
    Q_PROPERTY(QString toast READ toast NOTIFY toastChanged)
    Q_PROPERTY(bool reduceMotion READ reduceMotion CONSTANT)
    Q_PROPERTY(bool sidePanelVisible READ sidePanelVisible WRITE setSidePanelVisible NOTIFY sidePanelVisibleChanged)
    /// 侧板栏停靠在哪一侧："left" / "right"。只会启用一边，另一侧完全不占位、也不可见。
    Q_PROPERTY(QString dockSide READ dockSide WRITE setDockSide NOTIFY dockSideChanged)
    /// 调试用：覆盖「生效的 UI 缩放值」（0 = 跟随系统 DPR）。用于验证尺寸持久化与缩放相关设计。
    Q_PROPERTY(double uiScaleOverride READ uiScaleOverride WRITE setUiScaleOverride
               NOTIFY uiScaleOverrideChanged)
    /// 与缩放相关尺寸的统一入口：每个成员是模板化的 UI 数值属性（存 100% 缩放值，
    /// 对外只给逻辑值，写入即落盘）
    Q_PROPERTY(cpap::ui::UiProperties* ui READ ui CONSTANT)
    /// 全局多语言（Qt QTranslator + JSON 目录，切换后 QML 自动重译）
    Q_PROPERTY(cpap::TranslationManager* i18n READ i18n CONSTANT)
    Q_PROPERTY(int autohideMs READ autohideMs WRITE setAutohideMs NOTIFY autohideMsChanged)
    Q_PROPERTY(QPointF pointerPos READ pointerPos NOTIFY pointerPosChanged)
    /// 远程控制锁生效时，窗口标题显示“远程控制中”。
    Q_PROPERTY(bool remoteControlled READ remoteControlled NOTIFY remoteControlledChanged)
    Q_PROPERTY(bool nativeVideo READ nativeVideo CONSTANT)
    /// 当前交换链是否为线性 scRGB（决定 QML 颜色是否需要 sRGB→线性解码）。
    Q_PROPERTY(bool linearUi READ linearUi CONSTANT)
    /// UI 的 HDR 映射能力（只有 Windows 的 scRGB 交换链才有；Android/SDR 为 false）。
    Q_PROPERTY(bool hdrUiSupported READ hdrUiSupported CONSTANT)
    /// UI 白点模式：auto（跟随系统 SDR 白点）/ manual（用户指定绝对值）/ off（按 80nits 输出）。
    Q_PROPERTY(QString hdrUiMode READ hdrUiMode WRITE setHdrUiMode NOTIFY hdrUiChanged)
    /// 手动模式的绝对值（nits）。
    Q_PROPERTY(int hdrUiNits READ hdrUiNits WRITE setHdrUiNits NOTIFY hdrUiChanged)
    /// 自动模式下的系统 SDR 白点（nits），用于界面显示。
    Q_PROPERTY(int hdrUiAutoNits READ hdrUiAutoNits CONSTANT)
    /// 实际生效的 UI 白点（nits）。
    Q_PROPERTY(int hdrUiWhiteNits READ hdrUiWhiteNits NOTIFY hdrUiChanged)
    /// 使用 NativePipeline（FFmpeg + libplacebo）：视频层由场景纹理承载。
    Q_PROPERTY(bool nativePipeline READ nativePipeline CONSTANT)
    /// 视频纹理零拷贝（D3D11 直通场景图，不经过 CPU）。
    Q_PROPERTY(bool gpuZeroCopy READ gpuZeroCopy NOTIFY gpuZeroCopyChanged)
    Q_PROPERTY(bool windowChromeAvailable READ windowChromeAvailable CONSTANT)
    // 界面模式："window" = 传统多窗口；"embedded" = 子窗口全部嵌入主窗口
    // （浮动面板 + 侧板栏），适配 Android 无窗口环境。
    Q_PROPERTY(QString uiMode READ uiMode WRITE setUiMode NOTIFY uiModeChanged)
    Q_PROPERTY(bool embeddedUi READ embeddedUi NOTIFY uiModeChanged)
    Q_PROPERTY(QString backendName READ backendName CONSTANT)
    Q_PROPERTY(bool videoAvailable READ videoAvailable CONSTANT)
    /// 硬件解码选项（值/显示名）：平台决定，避免 QML 里出现平台专有名字。
    Q_PROPERTY(QVariantList hwdecValues READ hwdecValues CONSTANT)
    Q_PROPERTY(QVariantList hwdecLabels READ hwdecLabels CONSTANT)
    Q_PROPERTY(cpap::SettingsStore* settings READ settings CONSTANT)

public:
    AppController(PlayerService* player, InputRouter* router, QObject* parent = nullptr);

    PlayerService* player() const { return player_; }
    QString screen() const { return screen_; }
    bool fullscreen() const { return fullscreen_; }
    bool controlsVisible() const { return controlsVisible_; }
    bool focusVisible() const { return focusVisible_; }
    bool contextMenuOpen() const { return contextMenuOpen_; }
    bool dialogOpen() const { return dialogOpen_; }
    bool hasTouch() const;
    bool hasPointer() const;
    bool hasGamepad() const;
    QString gamepadKind() const;
    QString toast() const { return toast_; }
    bool reduceMotion() const;
    bool sidePanelVisible() const;
    void setSidePanelVisible(bool visible);
    QString dockSide() const;
    void setDockSide(const QString& side);
    cpap::ui::UiProperties* ui() const { return ui_; }
    TranslationManager* i18n() const { return i18n_; }
    double uiScaleOverride() const;
    void setUiScaleOverride(double scale);
    /// 应用窗口形状（圆角/直角；半径是全 UI 统一的那个逻辑像素值）
    Q_INVOKABLE void applyWindowShape(QObject* windowObject, bool rounded, int radiusLogical);
    int autohideMs() const;
    void setAutohideMs(int ms);
    QPointF pointerPos() const { return pointerPos_; }
    bool remoteControlled() const { return remoteControlled_; }
    void setRemoteControlled(bool value);
    bool nativeVideo() const;
    bool nativePipeline() const { return nativePipeline_; }
    bool gpuZeroCopy() const { return gpuZeroCopy_; }
    void setGpuZeroCopy(bool enabled) {
        if (gpuZeroCopy_ == enabled) return;
        gpuZeroCopy_ = enabled;
        emit gpuZeroCopyChanged();
    }
    bool windowChromeAvailable() const;
    bool linearUi() const;
    /// UI 是否需要做 HDR 映射（只有线性 scRGB 交换链才需要；Android 恒为 false）。
    bool hdrUiSupported() const { return linearUi(); }
    /// 系统 SDR 白点（nits），"自动"模式用的值。
    int hdrUiAutoNits() const;
    /// UI 白点模式："auto" | "manual" | "off"。
    QString hdrUiMode() const;
    void setHdrUiMode(const QString& mode);
    /// 手动模式的绝对值（nits）。
    int hdrUiNits() const;
    void setHdrUiNits(int nits);
    /// 实际生效的 UI 白点（nits）：off 固定 80（scRGB 基准），其余按模式取值。
    int hdrUiWhiteNits() const;
    QString uiMode() const;
    void setUiMode(const QString& mode);
    bool embeddedUi() const;
    QString backendName() const;
    bool videoAvailable() const { return videoAvailable_; }
    QVariantList hwdecValues() const;
    QVariantList hwdecLabels() const;
    SettingsStore* settings() const { return settings_; }

    /// 是否使用 NativePipeline（现在它是唯一后端）。
    void setNativePipeline(bool enabled);

public slots:
    void openUrl(const QUrl& url);
    void requestScreen(const QString& name);
    void toggleFullscreen();
    void exitFullscreen();
    void back();
    void toggleControls();
    void showControls();
    void openContextMenu();
    void closeContextMenu();
    void showToast(const QString& text);
    void setTextInputActive(bool active);
    void setDialogOpen(bool open);
    void setControlsVisible(bool visible);
    void quit();
    void requestOpenFile();
    void requestOpenUrl();
    void requestOptions();
    void requestOptionsAt(int page);

    /// 由组件级 InputScope 命中绑定后调用；返回是否命中已知动作。
    Q_INVOKABLE bool triggerActionByName(const QString& action, QPointF scenePos);
    Q_INVOKABLE void triggerAction(const QString& action, QPointF scenePos);

    /// 每个窗口一个纯视觉远程光标模型；QML 通过 window 对象获取。
    Q_INVOKABLE QObject* remoteCursorFor(QObject* window);
    /// 视频平面尺寸（物理像素），窗口/旋转变化时调用。
    Q_INVOKABLE void updateVideoSurfaceSize(int width, int height);

    /// 应用字幕字号/可见性（设置对话框调用）
    Q_INVOKABLE void applySubtitleStyle(const QVariantMap& style, bool visible);
    /// 明文字幕可选的字体族（系统已安装字体）。
    Q_INVOKABLE QStringList subtitleFontFamilies() const;
    /// 渲染分辨率倍数（视频/字幕的超采样倍数；来自设置 video/renderScale）。
    Q_INVOKABLE double renderScale() const;

    /// 应用画面滤镜设置（设置对话框调用）
    Q_INVOKABLE void applyVideoSettings();

    /// 单项视频选项（供设置对话框做实时预览）
    Q_INVOKABLE void setVideoOption(const QString& name, const QString& value);

    /// 动作目录：id / name / group / defaultKeys，用于后续绑定 UI
    Q_INVOKABLE QVariantList actionCatalog() const;

    /// 当前窗口所在屏幕的工作区（逻辑像素，已排除任务栏）
    Q_INVOKABLE QRect workArea(QObject* windowObject) const;

    /// 一次性设置窗口几何（x/y/宽/高）。
    /// 必须整体设置：分四次写 x/y/width/height 会让窗口先整体平移、再改变尺寸，
    /// 中间那一帧「本该固定的边」会短暂跑掉再收回 —— 拖边缩放时看起来就是高频抖动。
    Q_INVOKABLE void setWindowGeometry(QObject* windowObject, int x, int y, int width,
                                       int height);

    /// 请求窗口几何，**帧内合并、渲染前提交**（拖边缩放用）。
    /// 同一帧内的多次请求只提交最后一次，且提交点在本帧 polish/sync 之前：
    /// 窗口的位置尺寸与本帧布局、内容在同一次合成里生效，不会出现
    /// 「窗口已经挪到新位置、画面还是旧尺寸」的中间帧。
    Q_INVOKABLE void requestWindowGeometry(QObject* windowObject, int x, int y, int width,
                                           int height);

    /// 立刻提交尚未应用的窗口几何（关窗前、落盘前保证状态一致）。
    Q_INVOKABLE void flushWindowGeometry(QObject* windowObject);

    /// 调整窗口大小时锁定画面宽高比（设置 → 界面 → 窗口）。
    /// extraWidth/extraHeight 是客户区里不属于画面的尺寸（侧板栏、标题栏+底栏）。
    Q_INVOKABLE void setResizeAspectLock(QObject* windowObject, bool enabled, double aspect,
                                         int extraWidth, int extraHeight);

    // ---- 文件管理器（唯一主窗口内的「文件」标签页） ----
    /// 常用位置：home / desktop / downloads / videos / music / pictures（不存在则不返回）
    Q_INVOKABLE QVariantMap standardLocations() const;
    /// 本地磁盘根（Windows：C:\ 等；其他平台：/）
    Q_INVOKABLE QStringList localRoots() const;
    Q_INVOKABLE bool pathIsDir(const QString& path) const;
    Q_INVOKABLE bool pathExists(const QString& path) const;
    Q_INVOKABLE QString parentPath(const QString& path) const;
    /// 本地路径 → file: URL；`scheme://` 网络位置原样转成 URL。
    Q_INVOKABLE QUrl pathToUrl(const QString& path) const;
    /// file: URL → 本地路径（系统文件对话框返回的是 URL）
    Q_INVOKABLE QString localPath(const QUrl& url) const;
    /// 把 smb://host/share/path 规范成当前平台可用的路径
    /// （Windows → \\host\share\path；其他平台原样返回，由后续后端处理）。
    Q_INVOKABLE QString normalizeSharePath(const QString& path) const;
    /// 是否是自带客户端处理的 scheme:// 网络位置（smb/sftp/ftp/ftps/http/https）。
    Q_INVOKABLE bool isNetworkPath(const QString& path) const;
    /// 把凭据放进内存表（按 scheme://host:port 索引），不落盘。
    Q_INVOKABLE bool setNetworkCredentials(const QString& url, const QString& user,
                                           const QString& password,
                                           const QString& domain = QString());
    Q_INVOKABLE void clearNetworkCredentials(const QString& url);

signals:
    void screenChanged();
    /// UI 白点模式 / 手动值变更（主题单例据此重算所有颜色）。
    void hdrUiChanged();    void fullscreenChanged();
    void controlsVisibleChanged();
    void focusVisibleChanged();
    void contextMenuOpenChanged();
    void dialogOpenChanged();
    void gpuZeroCopyChanged();
    void deviceProfileChanged();
    void toastChanged();
    void confirmRequested();
    /// 「返回」（Esc / 手柄 B / 返回键）且没有其他消费者时触发：
    /// 单窗口下由 UI 决定把设置/文件视图切回播放器。
    void backRequested();
    /// 即将打开新媒体（含系统文件选择器 / 拖放 / 命令行）：UI 应回到播放视图。
    void mediaOpening();
    void focusMoveRequested(int direction);
    void openFileRequested();
    void openUrlRequested();
    void optionsRequested(int page);
    void userActivity();
    void statusBarVisibleChanged();
    void autohideMsChanged();
    void pointerPosChanged();
    void sidePanelVisibleChanged();
    void dockSideChanged();
    void uiScaleOverrideChanged();
    void uiModeChanged();
    void remoteControlledChanged();

private:
    void handleAction(ActionId action);
    void setScreen(const QString& name);
    void setFullscreenInternal(bool value);
    void refreshProfile();
    void saveResumePosition();
    QString resumeKey(const QString& url) const;
    /// 把设置里的字幕样式推给后端（打开媒体前与"默认样式"应用时各调一次）。
    void pushSubtitleOptions();

    PlayerService* player_ = nullptr;
    InputRouter* router_ = nullptr;
    SettingsStore* settings_ = nullptr;
    QString currentUrl_;
    int64_t pendingResumeMs_ = 0;
    float lastVolume_ = -1.0f;
    bool lastMuted_ = false;
    QPointF pointerPos_;
    bool remoteControlled_ = false;
    ui::UiProperties* ui_ = nullptr;
    TranslationManager* i18n_ = nullptr;
    QHash<QObject*, QObject*> cursorModels_;
    QString screen_ = QStringLiteral("home");
    bool fullscreen_ = false;
    bool controlsVisible_ = true;
    bool focusVisible_ = false;
    bool contextMenuOpen_ = false;
    bool dialogOpen_ = false;
    int contentHandle_ = -1;
    QString toast_;
    bool videoAvailable_ = false;
    bool nativePipeline_ = false;
    bool gpuZeroCopy_ = false;
};

} // namespace cpap
