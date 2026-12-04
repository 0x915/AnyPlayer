// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 管线契约 · 帧与色彩描述
//
// DecodedFrame 是「解码器 → 渲染器」之间唯一的数据形态。
// 它故意不暴露平台类型：硬件帧以不透明句柄 + Memory 枚举表达，
// 由 IFrameBridge（平台垫片）翻译成 VkImage。
#pragma once

#include <cstdint>
#include <memory>

namespace cpap::pipeline {

/// 色调映射/色彩转换所需的静态信息。来自码流（HDR10 SEI、DV RPU 等）。
struct ColorInfo {
    // 原始信号
    int primaries = 2;      ///< 1=bt709 9=bt2020 ...
    int transfer = 2;       ///< 1=bt709 16=PQ 18=HLG ...
    int matrix = 2;
    bool fullRange = false;

    /// 显示用亮度（EQ 白点），单位 nit。SDR 通常 100~203。
    double referenceWhiteNits = 100.0;

    // HDR10 静态元数据（源可能没有）
    bool hasHdrMetadata = false;
    double maxContentLightLevel = 0.0;   ///< MaxCLL, nit
    double maxFrameAverageLightLevel = 0.0; ///< MaxFALL, nit
    double maxLuminance = 0.0;
    double minLuminance = 0.0;

    bool dolbyVision = false;            ///< RPU 存在（当前由算法面处理）
};

/// 解码输出的内存形态。
enum class FrameMemory {
    Cpu = 0,          ///< 连续内存（AVFrame data[]）
    D3D11Texture,     ///< Windows: ID3D11Texture2D*（d3d11va）
    AndroidBuffer,    ///< Android: AHardwareBuffer*
    DmaBuf,           ///< Linux: dmabuf fd + DRM modifier
    VkImageNative     ///< 已是 VkImage（FFmpeg hw_device=vulkan 时）
};

/// 一帧解码结果。
struct DecodedFrame {
    FrameMemory memory = FrameMemory::Cpu;

    /// 平台句柄（语义由 memory 决定）。桥接层负责解释。
    std::shared_ptr<void> nativeHandle;

    /// 颜色/元数据
    ColorInfo color;

    int width = 0;
    int height = 0;
    int bitDepth = 8;
    int codedWidth = 0;   ///< 含裁剪前的对齐宽度（用于纹理 stride）
    int codedHeight = 0;

    int64_t ptsMs = 0;
    int64_t durationMs = 0;

    /// 保证底层资源在用完前不被回收（AVFrame、池引用、AHardwareBuffer 等）。
    std::shared_ptr<void> keepAlive;
};

/// 音频输出格式。管线与输出设备协商后的结果。
enum class AudioSampleFormat {
    U8 = 0,
    S16,
    S32,
    F32,
    F64
};

/// 音频直通（bitstream passthrough）编码。
enum class AudioBitstream {
    None = 0,
    Ac3,
    Eac3,
    TrueHd,
    Dts,
    DtsHd
};

struct AudioFormat {
    int sampleRate = 48000;
    int channels = 2;                                  ///< 声道数（>2 时为多声道）
    AudioSampleFormat sampleFormat = AudioSampleFormat::F32;
    AudioBitstream bitstream = AudioBitstream::None;   ///< 非 None 时走直通
    bool exclusive = false;                            ///< 独占模式（WASAPI Exclusive 等）
};

} // namespace cpap::pipeline
