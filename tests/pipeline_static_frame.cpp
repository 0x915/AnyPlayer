// SPDX-License-Identifier: LGPL-2.1-or-later
//
// S1 验收工具：FFmpeg 解一帧 → libplacebo/Vulkan 渲染 → 写出 PNG。
//
// 用法：
//   cpap_pipeline_frame --input <视频> [--frame N] [--time MS] [--out out.png]
//                       [--no-hw] [--width W] [--height H] [--device 名称] [--verbose]
//
// 与播放器共用同一份解码器 / 渲染器（src/pipeline/**），
// 因此它跑通即可认为 S1 的「Windows 静态帧出图」成立。
#include <QImage>
#include <QString>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>

#ifdef _DEBUG
#include <crtdbg.h>
#endif

#include "cpap/pipeline/decoder.h"
#include "cpap/pipeline/demuxer.h"
#include "cpap/pipeline/render_settings.h"
#include "cpap/pipeline/video_renderer.h"
#include "pipeline/ffmpeg/ffmpeg_decoder.h"
#include "pipeline/ffmpeg/ffmpeg_demuxer.h"
#include "pipeline/vulkan/placebo_renderer.h"
#include "pipeline/vulkan/vk_context.h"

namespace {

struct Options {
    std::string input;
    std::string output;
    std::string device;
    int frame = 0;
    int64_t timeMs = -1;
    int width = 0;
    int height = 0;
    bool hardware = true;
    bool verbose = false;
};

void usage()
{
    std::fprintf(stderr,
                 "用法: cpap_pipeline_frame --input <视频> [--frame N] [--time MS] [--out out.png]\n"
                 "                        [--no-hw] [--width W] [--height H] [--device 名称] [--verbose]\n");
}

bool parseArgs(int argc, char** argv, Options* out)
{
    for (int i = 1; i < argc; i++) {
        const std::string arg = argv[i];
        auto next = [&](const char* name) -> const char* {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "%s 缺少参数\n", name);
                return nullptr;
            }
            return argv[++i];
        };

        if (arg == "--input" || arg == "-i") {
            const char* v = next("--input");
            if (!v)
                return false;
            out->input = v;
        } else if (arg == "--out" || arg == "-o") {
            const char* v = next("--out");
            if (!v)
                return false;
            out->output = v;
        } else if (arg == "--frame") {
            const char* v = next("--frame");
            if (!v)
                return false;
            out->frame = std::atoi(v);
        } else if (arg == "--time") {
            const char* v = next("--time");
            if (!v)
                return false;
            out->timeMs = std::atoll(v);
        } else if (arg == "--width") {
            const char* v = next("--width");
            if (!v)
                return false;
            out->width = std::atoi(v);
        } else if (arg == "--height") {
            const char* v = next("--height");
            if (!v)
                return false;
            out->height = std::atoi(v);
        } else if (arg == "--device") {
            const char* v = next("--device");
            if (!v)
                return false;
            out->device = v;
        } else if (arg == "--no-hw") {
            out->hardware = false;
        } else if (arg == "--verbose" || arg == "-v") {
            out->verbose = true;
        } else if (arg == "--help" || arg == "-h") {
            usage();
            return false;
        } else {
            std::fprintf(stderr, "未知参数: %s\n", arg.c_str());
            usage();
            return false;
        }
    }

    if (out->input.empty()) {
        std::fprintf(stderr, "缺少 --input\n");
        usage();
        return false;
    }
    return true;
}

/// 解码到第 index 帧（0 基）。返回是否成功。
bool decodeFrame(cpap::pipeline::FfmpegDemuxer& demuxer,
                 cpap::pipeline::FfmpegDecoder& decoder, const Options& opts,
                 cpap::pipeline::DecodedFrame* out)
{
    int index = 0;
    cpap::pipeline::Packet packet;
    while (demuxer.readPacket(&packet)) {
        if (!decoder.sendPacket(&packet)) {
            std::fprintf(stderr, "送包失败: %s\n", decoder.lastError().c_str());
            return false;
        }
        packet.data.reset();

        while (decoder.receiveFrame(out)) {
            const bool byTime = opts.timeMs >= 0 && out->ptsMs >= opts.timeMs;
            const bool byIndex = opts.timeMs < 0 && index >= opts.frame;
            if (byTime || byIndex)
                return true;
            index++;
        }
    }

    std::fprintf(stderr, "只解出 %d 帧，没有目标帧\n", index);
    return false;
}

} // namespace

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);

#ifdef _DEBUG
    // 调试 CRT 默认把断言弹成对话框；命令行工具必须改成写 stderr，否则会挂住。
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
#endif

    Options opts;
    if (!parseArgs(argc, argv, &opts))
        return 1;

    const auto started = std::chrono::steady_clock::now();

    cpap::pipeline::FfmpegDemuxer demuxer;
    std::string err;
    if (!demuxer.open(opts.input, &err)) {
        std::fprintf(stderr, "%s\n", err.c_str());
        return 1;
    }

    const auto& info = demuxer.info();
    const auto* video = info.videoStream();
    if (!video) {
        std::fprintf(stderr, "文件没有视频流\n");
        return 1;
    }

    cpap::pipeline::DecoderConfig cfg;
    cfg.preferHardware = opts.hardware;

    cpap::pipeline::FfmpegDecoder decoder;
    if (!decoder.openStream(demuxer, cfg, &err)) {
        std::fprintf(stderr, "打开解码器失败: %s\n", err.c_str());
        return 1;
    }

    std::printf("输入: %s\n", opts.input.c_str());
    std::printf("容器: %s  视频: %s %dx%d %.3ffps %dbit  色度/矩阵: %d/%d/%d\n",
                info.container.c_str(), video->codec.c_str(), video->width, video->height,
                video->frameRate, video->bitDepth, video->color.primaries,
                video->color.transfer, video->color.matrix);
    std::printf("解码: %s\n", decoder.hwTag().c_str());

    cpap::pipeline::DecodedFrame frame;
    if (!decodeFrame(demuxer, decoder, opts, &frame)) {
        return 1;
    }
    std::printf("取帧: pts=%lldms  %dx%d  planes=%d  depth=%d\n",
                static_cast<long long>(frame.ptsMs), frame.width, frame.height,
                frame.numPlanes, frame.bitDepth);

    cpap::pipeline::VkContextOptions vkOpts;
    vkOpts.swapchainColorspace = true;
    vkOpts.deviceName = opts.device;
    if (opts.verbose) {
        vkOpts.logCallback = [](void*, int, const char* msg) { std::printf("  [vk] %s\n", msg); };
    }

    cpap::pipeline::VkContext vk;
    if (!vk.create(vkOpts, &err)) {
        std::fprintf(stderr, "创建 Vulkan 上下文失败: %s\n", err.c_str());
        return 1;
    }
    std::printf("渲染: %s\n", vk.detail().c_str());

    cpap::pipeline::RenderSettings settings;
    cpap::pipeline::OutputSpec output;
    output.width = opts.width > 0 ? opts.width : frame.width;
    output.height = opts.height > 0 ? opts.height : frame.height;
    output.colorSpace = cpap::pipeline::OutputColorSpace::SdrRec709;
    output.bitDepth = 8;
    output.sdrWhiteNits = 203.0;

    cpap::pipeline::PlaceboVkRenderer renderer;
    if (!renderer.init(settings, output, &vk, &err)) {
        std::fprintf(stderr, "初始化渲染器失败: %s\n", err.c_str());
        return 1;
    }

    cpap::pipeline::RenderTarget target;
    target.width = output.width;
    target.height = output.height;
    target.bitDepth = 8;
    target.colorSpace = cpap::pipeline::OutputColorSpace::SdrRec709;

    const std::vector<cpap::pipeline::OverlayLayer> overlays;
    if (!renderer.render(frame, nullptr, overlays, target, &err)) {
        std::fprintf(stderr, "渲染失败: %s\n", err.c_str());
        return 1;
    }

    std::vector<uint8_t> rgba;
    int outW = 0;
    int outH = 0;
    if (!renderer.readbackRgba8(&rgba, &outW, &outH, &err)) {
        std::fprintf(stderr, "回读失败: %s\n", err.c_str());
        return 1;
    }

    const QString outputPath = opts.output.empty() ? QStringLiteral("frame.png")
                                                   : QString::fromStdString(opts.output);
    QImage image(rgba.data(), outW, outH, outW * 4, QImage::Format_RGBA8888);
    if (!image.save(outputPath)) {
        std::fprintf(stderr, "保存 PNG 失败: %s\n", outputPath.toUtf8().constData());
        return 1;
    }

    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - started)
                             .count();
    std::printf("输出: %s  %dx%d  %lldms\n", outputPath.toUtf8().constData(), outW, outH,
                static_cast<long long>(elapsed));
    return 0;
}
