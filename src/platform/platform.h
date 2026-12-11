// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 平台类（doc/00 C2、doc/10 §9）
//
// 上层（UI / 应用 / 播放器 / 核心库 / 杂项工具）**不允许**直接使用系统接口或
// 其他平台依赖的接口：Win32、DXGI、JNI、SAF、注册表、系统路径枚举……
// 一律通过本类暴露的方法完成。每个平台在自己的实现文件里给出功能实现
// （`src/platform/<os>/`），由 CMake 按平台选择，因此共享代码里**没有**
// 任何 `#if defined(Q_OS_*)` 分支。
//
// 允许继承本类给某个平台追加方法和实现（例如 Android 的 SAF 细节），
// 但这些追加接口**不得**被上层直接调用：上层只能看到 Platform 的接口，
// 平台特有能力要在这里定义成通用语义（返回空/false 表示不支持），
// 也就是「调用时做好分支屏蔽」。
#pragma once

#include <QRect>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QUrl>

#include <functional>
#include <memory>

class QQuickItem;
class QWindow;

namespace cpap {

enum class PlatformKind {
    Windows = 0,
    Android,
    Linux,
    Other,
};

/// 可播放目标的解析结果。
struct PlayableTarget {
    /// 后端可直接打开的路径（`/proc/self/fd/N`、本地路径或原样 URL）；空 = 无法读取。
    QString path;
    /// 需要保持打开的原生句柄（Android content:// 的 fd）；-1 = 无。
    int handle = -1;
};

/// 平台抽象基类。默认实现给出「该能力不存在」的安全行为，
/// 各平台只覆盖自己真正实现的部分。
class Platform {
public:
    virtual ~Platform() = default;

    virtual PlatformKind kind() const = 0;
    /// 日志/能力摘要用的短标签（"windows" / "android" / "linux"）。
    virtual const char* name() const = 0;

    // ---------- 应用启动装配（组合根在 QGuiApplication 之后调用） ----------
    /// 设置与平台相关的图形环境（渲染后端、HDR 交换链、alpha 缓冲），
    /// 必须在任何窗口创建之前调用。
    virtual void configureGraphics() {}
    /// 注册平台提供的 QML 类型（例如视频输出项）。不支持的平台为空实现。
    virtual void registerQmlTypes() {}
    /// 注册进程级运行时依赖（Android: 把 JavaVM 交给 FFmpeg）。
    virtual void registerRuntime() {}

    /// 安装崩溃诊断（不弹系统错误报告、异常打到终端与日志）。
    /// 平台相关：Windows 关闭 WER/JIT 对话框并装未处理异常过滤器；其他平台为空。
    virtual void installCrashHandler() {}

    // ---------- 窗口外壳 ----------
    /// 是否存在桌面式窗口外壳（自绘标题栏、可拖动/缩放的窗口）。Android 返回 false。
    virtual bool hasDesktopWindowChrome() const = 0;
    /// 给无边框窗口套上系统风格的边框（Windows：DWM 深色边框）。
    virtual void applyNativeWindowFrame(QWindow*) {}
    /// 设置窗口形状：圆角用窗口区域裁出来（外侧真透明），false 为方角。
    virtual void applyWindowShape(QWindow*, bool /*rounded*/, int /*radiusLogical*/) {}
    /// 调整窗口大小时锁定画面宽高比（Windows：WM_SIZING 钩子）。
    virtual void setWindowResizeAspect(QWindow*, bool /*enabled*/, double /*aspect*/,
                                       int /*extraWidth*/, int /*extraHeight*/) {}
    /// 窗口所在屏幕的可用工作区，单位与 `QWindow` 几何一致（设备无关像素）。
    virtual QRect workArea(QWindow* window) const;

    // ---------- 显示能力 ----------
    virtual bool displayHdrActive() const { return false; }
    virtual double displaySdrWhiteNits() const { return 203.0; }
    /// 显示器峰值亮度（nits）；0 = 未知。HDR 直通时作为 libplacebo 的目标峰值，
    /// 否则会被当成 SDR 目标，把所有高光压到 SDR 白点以内。
    virtual double displayPeakNits() const { return 0.0; }
    /// 首选硬件解码器的短名（"d3d11va" / "mediacodec" / "vaapi"；空 = 不支持）。
    virtual QString hardwareDecoderName() const { return {}; }
    /// 首选硬件解码器的显示名（"D3D11VA" / "MediaCodec" / "VA-API"）。
    virtual QString hardwareDecoderLabel() const { return {}; }

    // ---------- 路径与文件系统枚举 ----------
    /// 把网络共享 URL 规范成本平台可用的路径（Windows: smb:// → \\host\share）。
    virtual QString normalizeNetworkPath(const QString& path) const { return path; }
    /// 解析待播放 URL（Android content:// 需要转成 fd 路径）。
    virtual PlayableTarget resolvePlayable(const QUrl& url) const;
    /// 释放 `resolvePlayable` 返回的句柄。
    virtual void releasePlayable(int /*handle*/) {}
    /// 常用位置（主目录 / 桌面 / 下载 / 视频 / 音乐 / 图片），不存在的不出现。
    virtual QVariantMap standardLocations() const;
    /// 存储根（磁盘/卷）。
    virtual QStringList storageRoots() const;
    /// 存储卷详情：每项 { path, label, total, free }（total/free 为字节数）。
    /// 默认实现基于 QStorageInfo；不提供卷信息的平台可只返回 path。
    virtual QVariantList storageVolumes() const;
    /// 应用配置目录（设置文件所在目录，不存在时创建）。
    virtual QString configDirectory() const;
    /// 日志目录（不存在时创建）。
    virtual QString logDirectory() const;
    /// 老版本（QSettings 默认位置）留下的配置项；空 = 无可迁移内容。
    virtual QVariantMap legacySettings() const;

    // ---------- 系统文件选择器 ----------
    /// 打开系统选择器；返回 true 表示由平台接管（Android SAF）。
    virtual bool openSystemFilePicker() { return false; }
    /// 选择结果回调（content:// URI），在 GUI 线程调用。
    virtual void setSystemFilePickedHandler(std::function<void(const QString&)>) {}

    /// 视频输出项：平台是否支持 GPU 零拷贝（不支持时走 CPU 回读）。
    virtual bool supportsVideoZeroCopy() const { return false; }

    // ---------- 视频输出项 ----------
    /// QML 类型名 `VideoOutputItem`：UI 只说「给我一个视频输出项」，
    /// 具体是零拷贝还是回读由平台实现决定。
    virtual bool hasVideoOutputItem() const { return false; }
};

/// 进程内唯一的平台实例（首次调用时创建，进程生命周期内有效）。
Platform& platform();

/// 由 `src/platform/<os>/` 提供：创建本平台的实例。
std::unique_ptr<Platform> createPlatform();

} // namespace cpap
