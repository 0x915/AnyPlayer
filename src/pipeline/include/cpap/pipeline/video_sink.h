// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 管线契约 · 视频呈现
//
// 两条路线，同一个接口；UI 只看 VideoCaps::sink：
//   A. SceneTexture  —— 渲染结果作为 QML 场景图纹理：浮层直接叠在视频上，
//                      单一交换链，HDR 由 Qt（QSG_RHI_HDR=scrgb|hdr10）负责。
//   B. NativeSurface —— 自建 VkSwapchain（或用引擎自绘）：HDR 由我们自己
//                      设置 colorspace/元数据；浮层改用「穿透置顶窗」。
// 二者对用户呈现的视觉结果必须一致（布局、尺寸、交互完全相同）。
#pragma once

#include <functional>
#include <string>

#include "cpap/pipeline/video_caps.h"
#include "cpap/pipeline/video_renderer.h"

namespace cpap::pipeline {

class IVideoSink {
public:
    virtual ~IVideoSink() = default;

    /// 绑定窗口（纹理路线用 QQuickWindow；自建交换链用原生句柄）。
    virtual bool attach(void* nativeWindow, std::string* err) = 0;

    /// 当前可用的渲染目标（尺寸/位深/色彩空间）。
    virtual RenderTarget currentTarget() const = 0;

    /// 窗口尺寸变化。
    virtual void resize(int width, int height, double devicePixelRatio) = 0;

    /// 提交一帧（纹理路线：更新 QSG 纹理并触发 update()；交换链路线：present）。
    virtual void present() = 0;

    /// 交换链是否支持 HDR；返回实际采用的空间（可能回落 SDR）。
    virtual OutputColorSpace negotiateColorSpace(bool displayHdr, int preferredBitDepth) = 0;

    /// 帧就绪回调（渲染线程调用，实现内部转成 GUI 线程的 update()）。
    std::function<void()> frameReady;

    /// HDR 是否真的生效（用于 UI 提示「HDR 未启用」）。
    virtual bool hdrActive() const = 0;
};

} // namespace cpap::pipeline
