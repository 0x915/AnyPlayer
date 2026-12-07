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
#include <QRegion>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <memory>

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

/// 圆角矩形区域（原生像素）。用逐行矩形拼出来，系统据此裁剪窗口：
/// 圆角外侧是真的没有像素，而不是用背景色填出来的。
QRegion roundedRegion(int width, int height, int radius) {
    const int r = qMin(radius, qMin(width, height) / 2);
    if (r <= 0)
        return QRegion(0, 0, width, height);

    QRegion region(0, r, width, height - 2 * r);
    for (int y = 0; y < r; ++y) {
        const qreal dy = r - y - 0.5;
        const int inset = r - int(std::lround(std::sqrt(qreal(r) * r - dy * dy)));
        region += QRect(inset, y, width - 2 * inset, 1);
        region += QRect(inset, height - 1 - y, width - 2 * inset, 1);
    }
    return region;
}

/// 枚举主显示器，读 DXGI_OUTPUT_DESC1 的 HDR 状态与亮度。
struct HdrDesc {
    bool hdr = false;
    double maxLum = 0.0;
    double minLum = 0.0;
    UINT bits = 8;
};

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
    // HDR 交给 Qt 的 HDR 交换链（Qt 6.8 只在 D3D11 后端实现），
    // 必须在任何窗口创建之前设置。
    qputenv("QSG_RHI_BACKEND", "d3d11");
    if (!qEnvironmentVariableIsSet("QSG_RHI_HDR") && !qEnvironmentVariableIsSet("CPAP_FORCE_SDR"))
        qputenv("QSG_RHI_HDR", "scrgb");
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
    if (!window)
        return;

    // 形状由我们自己按 QRegion 裁：DWM 的圆角对无边框窗口不生效，而且会和
    // 我们的圆角叠加，所以统一关掉。
    if (const HWND hwnd = reinterpret_cast<HWND>(window->winId())) {
        const int corner = 1;   // DWMWCP_DONOTROUND
        DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner,
                              sizeof(corner));
    }

    if (!rounded || radiusLogical <= 0) {
        window->setMask(QRegion());
        return;
    }

    const qreal dpr = window->devicePixelRatio();
    const int w = qRound(window->width() * dpr);
    const int h = qRound(window->height() * dpr);
    const int r = qRound(radiusLogical * dpr);
    if (w <= 0 || h <= 0)
        return;
    window->setMask(roundedRegion(w, h, r));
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
    // Windows 默认 SDR 白点为 80 nits 的映射；桌面滑块通常落在 180~240。
    // 这里给出 Qt scRGB 合成常用的默认值，后续可按 DXGI 元数据细化。
    return 203.0;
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
