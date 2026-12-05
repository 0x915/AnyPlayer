// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 管线契约 · 解码器插槽
//
// 目标：Windows / Android / Linux 共用同一份 FFmpegDecoder，
// 平台差异只体现在「选择哪个 AVHWDeviceType」以及 IFrameBridge 的垫片实现。
#pragma once

#include <string>
#include <vector>

#include "cpap/pipeline/video_frame.h"
#include "cpap/pipeline/video_caps.h"

namespace cpap::pipeline {

struct DecoderConfig {
    /// 硬件解码期望：true = 优先硬件，失败自动回落软件
    bool preferHardware = true;
    /// 允许的最大位深（10/12），0 = 不限制
    int maxBitDepth = 0;
    /// 线程数（软件解码），0 = 自动
    int threads = 0;
    /// 低延迟模式（用于缩略图解码器）
    bool lowLatency = false;
    /// 硬件帧直通：不拷回 CPU，直接以平台句柄交给渲染器（省一次 4K 全帧拷贝）
    bool passthroughHwFrames = false;
    /// 硬件解码使用的外部设备（Windows: ID3D11Device*），必须与渲染器同一设备。
    void* hwDevice = nullptr;
};

class IDecoder {
public:
    virtual ~IDecoder() = default;

    /// 打开媒体；实现内部完成 hwaccel 探测：
    ///   1) AV_HWDEVICE_TYPE_VULKAN（最省事：AVVkFrame 直接可被 libplacebo 导入）
    ///   2) 平台首选（d3d11va / mediacodec / vaapi）
    ///   3) 软件
    /// 返回 false 时 err 必须包含可读原因（会进日志与「媒体信息」）。
    virtual bool open(const std::string& url, const DecoderConfig& cfg, std::string* err) = 0;

    /// 当前实际生效的解码方式（open 成功后有效）。
    virtual DecoderKind kind() const = 0;

    /// 送一个包，吐出 0..n 帧。返回 false 表示致命错误。
    virtual bool sendPacket(const void* packet) = 0;

    /// 取一帧；无帧时返回 false（EAGAIN 不是错误）。
    virtual bool receiveFrame(DecodedFrame* out) = 0;

    /// seek / 切轨后清空内部状态。
    virtual void flush() = 0;
};

} // namespace cpap::pipeline
