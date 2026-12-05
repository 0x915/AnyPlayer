// SPDX-License-Identifier: LGPL-2.1-or-later
#include "platform_capabilities.h"

#if defined(Q_OS_ANDROID)
#include "android_content_uri.h"
#include "android_file_picker.h"

#include <unistd.h>
#endif

#include <QtGlobal>

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <dxgi1_6.h>
#endif

#if defined(Q_OS_WIN)
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "dxgi.lib")
#endif

#include <QWindow>

namespace cpap {

bool hasDesktopWindowChrome() {
#if defined(Q_OS_ANDROID)
    return false;
#else
    return true;
#endif
}

void applyNativeWindowFrame(QWindow* window) {
#if defined(Q_OS_WIN)
    if (!window) return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd) return;

    // 与系统对话框一致的深色边框 + 圆角（Windows 11）。
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));

    const int corner = 2;   // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));

    // COLORREF: 0x00BBGGRR —— 取主题边框色附近的中性灰
    const COLORREF borderColor = RGB(0x4A, 0x4A, 0x4A);
    DwmSetWindowAttribute(hwnd, 34 /*DWMWA_BORDER_COLOR*/, &borderColor, sizeof(borderColor));
#else
    (void)window;
#endif
}

bool supportsNativeHdrWindow() {
#if defined(Q_OS_WIN)
    return true;
#else
    return false;
#endif
}

namespace {

#if defined(Q_OS_WIN)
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
#endif

} // namespace

bool displayHdrActive()
{
#if defined(Q_OS_WIN)
    HdrDesc desc;
    return queryHdrDesc(&desc) && desc.hdr;
#else
    return false;
#endif
}

double displaySdrWhiteNits()
{
#if defined(Q_OS_WIN)
    // Windows 默认 SDR 白点为 80 nits 的映射；桌面滑块通常落在 180~240。
    // 这里给出 Qt scRGB 合成常用的默认值，后续可按 DXGI 元数据细化。
    HdrDesc desc;
    if (queryHdrDesc(&desc) && desc.hdr)
        return 203.0;
#endif
    return 203.0;
}

QString resolvePlayableUrl(const QUrl& url, int* handle) {
    if (handle) *handle = -1;

#if defined(Q_OS_ANDROID)
    if (url.scheme().compare(QStringLiteral("content"), Qt::CaseInsensitive) == 0) {
        const int fd = openAndroidContentFd(url.toString());
        if (fd < 0) return {};
        if (handle) *handle = fd;
        return QStringLiteral("/proc/self/fd/%1").arg(fd);
    }
#endif

    if (url.isLocalFile()) return url.toLocalFile();
    return url.toString();
}

void closePlayableHandle(int handle) {
#if defined(Q_OS_ANDROID)
    if (handle >= 0) ::close(handle);
#else
    (void)handle;
#endif
}

bool openSystemFilePicker() {
#if defined(Q_OS_ANDROID)
    return openAndroidFilePicker();
#else
    return false;
#endif
}

void setSystemFilePickedHandler(std::function<void(const QString&)> handler) {
#if defined(Q_OS_ANDROID)
    setAndroidFilePickedHandler(std::move(handler));
#else
    (void)handler;
#endif
}

} // namespace cpap
