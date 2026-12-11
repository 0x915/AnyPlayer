// SPDX-License-Identifier: LGPL-2.1-or-later
#include "win_platform.h"
#include "win_video_output.h"

#include <QtGlobal>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <dwmapi.h>
#include <dxgi1_6.h>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "dxgi.lib")

#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <QPointer>
#include <QQuickWindow>
#include <QRegion>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace cpap {
namespace {

/// 调整窗口大小时保持画面宽高比：拦 WM_SIZING，把外框 RECT 修正到
/// 「客户区 - 非画面部分」正好等于画面宽高比。
struct WindowAspectFilter : QAbstractNativeEventFilter {
    QPointer<QWindow> window;
    HWND hwnd = nullptr;
    bool enabled = false;
    double aspect = 16.0 / 9.0;
    int extraWidth = 0;    ///< 侧板栏宽度（客户区里不属于画面的部分）
    int extraHeight = 0;   ///< 标题栏 + 进度条 + 工具栏

    bool nativeEventFilter(const QByteArray& type, void* message, qintptr*) override
    {
        if (!enabled || type != "windows_generic_MSG" || !hwnd || !window)
            return false;
        MSG* msg = static_cast<MSG*>(message);
        if (!msg || msg->message != WM_SIZING || msg->hwnd != hwnd)
            return false;
        auto* rc = reinterpret_cast<RECT*>(msg->lParam);
        if (!rc)
            return false;

        // 边框/阴影尺寸（外框 - 客户区），随窗口缩放保持不变。
        const int frameW = std::max(0, window->frameGeometry().width() - window->width());
        const int frameH = std::max(0, window->frameGeometry().height() - window->height());

        const int outerW = rc->right - rc->left;
        const int outerH = rc->bottom - rc->top;
        const int videoW = std::max(1, outerW - frameW - extraWidth);
        const int videoH = std::max(1, outerH - frameH - extraHeight);

        const UINT edge = UINT(msg->wParam);
        const bool horizontalDrag = (edge == WMSZ_LEFT || edge == WMSZ_RIGHT);

        if (horizontalDrag) {
            // 横向拖动：高度跟着宽度走（顶边固定）
            const int wantVideoH = std::max(1, int(std::lround(videoW / aspect)));
            const int wantOuterH = wantVideoH + extraHeight + frameH;
            rc->bottom = rc->top + wantOuterH;
        } else if (edge == WMSZ_TOP || edge == WMSZ_BOTTOM) {
            // 纵向拖动：宽度跟着高度走（左边固定，向右伸展）
            const int wantVideoW = std::max(1, int(std::lround(videoH * aspect)));
            const int wantOuterW = wantVideoW + extraWidth + frameW;
            rc->right = rc->left + wantOuterW;
        } else {
            // 角拖动：按宽度算高度，保持被拖动的那个角不动
            const int wantVideoH = std::max(1, int(std::lround(videoW / aspect)));
            const int wantOuterH = wantVideoH + extraHeight + frameH;
            const bool topEdge = (edge == WMSZ_TOPLEFT || edge == WMSZ_TOPRIGHT);
            if (topEdge)
                rc->top = rc->bottom - wantOuterH;
            else
                rc->bottom = rc->top + wantOuterH;
        }
        return false;   // 让 Qt 继续处理（我们只改了 RECT）
    }
};

/// 枚举主显示器，读 DXGI_OUTPUT_DESC1 的 HDR 状态与亮度。
struct HdrDesc {
    bool hdr = false;
    double maxLum = 0.0;
    double minLum = 0.0;
    UINT bits = 8;
};

/// 系统 SDR 白点（nits）。Windows 把它当「SDR 100% 白应该显示多亮」，
/// DISPLAYCONFIG_SDR_WHITE_LEVEL 以 1/1000 的 80nits 为单位。
double querySdrWhiteLevelNits()
{
    UINT32 pathCount = 0;
    UINT32 modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
        return 0.0;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount,
                           modes.data(), nullptr)
        != ERROR_SUCCESS)
        return 0.0;
    for (UINT32 i = 0; i < pathCount; ++i) {
        DISPLAYCONFIG_SDR_WHITE_LEVEL white{};
        white.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL;
        white.header.size = sizeof(white);
        white.header.adapterId = paths[i].targetInfo.adapterId;
        white.header.id = paths[i].targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&white.header) == ERROR_SUCCESS && white.SDRWhiteLevel > 0)
            return double(white.SDRWhiteLevel) * 80.0 / 1000.0;
    }
    return 0.0;
}

bool queryHdrDesc(HdrDesc* out)
{
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))))
        return false;

    bool found = false;
    for (UINT a = 0; !found; ++a) {
        IDXGIAdapter1* adapter = nullptr;
        if (factory->EnumAdapters1(a, &adapter) == DXGI_ERROR_NOT_FOUND)
            break;
        for (UINT o = 0; !found; ++o) {
            IDXGIOutput* output = nullptr;
            if (adapter->EnumOutputs(o, &output) == DXGI_ERROR_NOT_FOUND)
                break;
            IDXGIOutput6* output6 = nullptr;
            if (SUCCEEDED(output->QueryInterface(__uuidof(IDXGIOutput6),
                                                 reinterpret_cast<void**>(&output6)))) {
                DXGI_OUTPUT_DESC1 desc{};
                if (SUCCEEDED(output6->GetDesc1(&desc))
                    && desc.AttachedToDesktop
                    && (desc.DesktopCoordinates.left <= 0 && desc.DesktopCoordinates.top <= 0)) {
                    out->hdr = desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
                    out->maxLum = desc.MaxLuminance;
                    out->minLum = desc.MinLuminance;
                    out->bits = desc.BitsPerColor;
                    found = true;
                }
                output6->Release();
            }
            output->Release();
        }
        adapter->Release();
    }
    factory->Release();
    return found;
}

} // namespace

void WinPlatform::configureGraphics() {
    // HDR 交给 Qt 的 HDR 交换链，必须在任何窗口创建之前设置。
    // 默认 D3D11（零拷贝要用 Qt 的 D3D11 设备与 libplacebo 共享）；
    // 可用 QSG_RHI_BACKEND=vulkan 覆盖做实验（此时零拷贝会回落回读路径）。
    if (!qEnvironmentVariableIsSet("QSG_RHI_BACKEND"))
        qputenv("QSG_RHI_BACKEND", "d3d11");
    const bool forceSdr = qEnvironmentVariableIsSet("CPAP_FORCE_SDR");
    // 只有显示器确实处于 HDR 模式才请求 scRGB 交换链：
    // D3D11 后端会自行拒绝（isFormatSupported 检查 DXGI 色彩空间），
    // 但 Vulkan 后端只匹配 surface 格式，Windows HDR 关闭时照样会建出
    // scRGB 交换链，结果是整幅画面按线性输出却由 SDR 合成器解释（发灰发暗）。
    const bool hdrDisplay = !forceSdr && displayHdrActive();
    if (!qEnvironmentVariableIsSet("QSG_RHI_HDR") && hdrDisplay)
        qputenv("QSG_RHI_HDR", "scrgb");

    // Qt Quick 不做 SDR 内容管理：scRGB 交换链要做 sRGB→线性 + SDR 白点校正，
    // 否则主题里的 #1E1E1E 会当成线性值直接进线性缓冲，整块 UI 发白发灰。
    // 这里把换算系数交给 QML 主题（见 theme/MpcTheme.js 的 lin()）。
    const bool linearUi = !forceSdr
                          && qEnvironmentVariable("QSG_RHI_HDR") == QLatin1String("scrgb");
    if (auto* app = QCoreApplication::instance()) {
        const double whiteNits = displaySdrWhiteNits();
        // QML 主题单例（theme/Mpc.qml）据此决定是否线性化、按多少 nits 输出 UI。
        app->setProperty("cpapLinearUi", linearUi);
        app->setProperty("cpapSdrWhiteNits", whiteNits);
        qInfo() << "[cpap] UI 色彩空间：线性（scRGB）=" << linearUi
                << "SDR 白点=" << whiteNits << "nits";
    }

    // 圆角需要窗口表面本身支持 alpha（圆角外侧是真透明），
    // 必须在窗口创建之前打开。窗口形状由 QML 的圆角背景绘制，
    // 不再依赖 Win32 窗口区域（D3D11 交换链不受 SetWindowRgn 裁剪）。
    QQuickWindow::setDefaultAlphaBuffer(true);
}

void WinPlatform::registerQmlTypes() {
    registerD3d11VideoOutputItem();
}

void WinPlatform::applyNativeWindowFrame(QWindow* window) {
    if (!window) return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd) return;

    // 与系统对话框一致的深色边框（圆角偏好由 applyWindowShape 单独控制：
    // 界面层按「圆角/直角」设置决定，避免这里覆盖用户的选择）。
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));

    // COLORREF: 0x00BBGGRR —— 取主题边框色附近的中性灰
    const COLORREF borderColor = RGB(0x4A, 0x4A, 0x4A);
    DwmSetWindowAttribute(hwnd, 34 /*DWMWA_BORDER_COLOR*/, &borderColor, sizeof(borderColor));
}

void WinPlatform::applyWindowShape(QWindow* window, bool rounded, int radiusLogical) {
    Q_UNUSED(rounded);
    Q_UNUSED(radiusLogical);
    if (!window)
        return;

    // 窗口形状由 QML 的圆角背景绘制（窗口表面带 alpha，圆角外侧真透明）。
    // 这里只负责两件事：
    //   1) 关掉系统圆角偏好，避免 DWM 再按自己的半径裁一遍（会和我们的形状叠加）；
    //   2) 清掉可能遗留的窗口区域（旧实现用 QRegion 裁，D3D11 交换链并不受它裁剪，
    //      但残留的区域仍会影响部分合成路径与命中测试）。
    if (const HWND hwnd = reinterpret_cast<HWND>(window->winId())) {
        const int corner = 1;   // DWMWCP_DONOTROUND
        DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner,
                              sizeof(corner));
    }
    window->setMask(QRegion());
}

void WinPlatform::setWindowResizeAspect(QWindow* window, bool enabled, double aspect,
                                        int extraWidth, int extraHeight) {
    // WM_SIZING 钩子：在系统真正改变窗口大小之前，把 RECT 修正成「画面保持宽高比」。
    // 用原生事件过滤器（在 Qt 自己的处理之前收到消息），就地修改 RECT 即可。
    static WindowAspectFilter filter;
    static bool installed = false;
    if (!installed) {
        if (QCoreApplication::instance())
            QCoreApplication::instance()->installNativeEventFilter(&filter);
        installed = true;
    }
    filter.window = window;
    filter.hwnd = window ? reinterpret_cast<HWND>(window->winId()) : nullptr;
    filter.enabled = enabled && window && aspect > 0.01;
    filter.aspect = aspect > 0.01 ? aspect : 16.0 / 9.0;
    filter.extraWidth = extraWidth;
    filter.extraHeight = extraHeight;
}

bool WinPlatform::displayHdrActive() const {
    HdrDesc desc;
    return queryHdrDesc(&desc) && desc.hdr;
}

double WinPlatform::displaySdrWhiteNits() const {
    // Windows 的「SDR 内容亮度」滑块，Qt scRGB 交换链按它把 SDR 白映射到 nits。
    const double queried = querySdrWhiteLevelNits();
    if (queried > 1.0)
        return queried;
    return 203.0;   // 读不到时用 Qt 文档里的常见默认值
}

double WinPlatform::displayPeakNits() const {
    HdrDesc desc;
    if (queryHdrDesc(&desc) && desc.maxLum > 0.0)
        return desc.maxLum;
    return 0.0;
}

QString WinPlatform::normalizeNetworkPath(const QString& path) const {
    // smb://host/share/dir → \\host\share\dir
    if (!path.startsWith(QStringLiteral("smb://"), Qt::CaseInsensitive))
        return path;
    QString rest = path.mid(6);
    while (rest.endsWith(QLatin1Char('/')))
        rest.chop(1);
    rest.replace(QLatin1Char('/'), QLatin1Char('\\'));
    return QStringLiteral("\\\\") + rest;
}

std::unique_ptr<Platform> createPlatform() {
    return std::make_unique<WinPlatform>();
}

} // namespace cpap
