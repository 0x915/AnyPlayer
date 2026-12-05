// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/subtitle/ass_engine.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>

#include <ass/ass.h>

namespace cpap::pipeline {

namespace {

void messageCallback(int level, const char* fmt, va_list args, void* data)
{
    auto* self = static_cast<AssEngine*>(data);
    if (!self || !fmt)
        return;
    char buf[1024];
    std::vsnprintf(buf, sizeof buf, fmt, args);
    self->onLibassMessage(level, buf);
}

/// Fast path：单条 ASS_Image 的合成（绝大多数帧只有 1~3 层）。
struct Accum {
    // 预乘累积（float，0..1）
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f;
};

} // namespace

AssEngine::AssEngine() = default;

AssEngine::~AssEngine()
{
    if (track_)
        ass_free_track(track_);
    if (renderer_)
        ass_renderer_done(renderer_);
    if (library_)
        ass_library_done(library_);
}

bool AssEngine::init(std::string* err)
{
    if (library_)
        return true;

    library_ = ass_library_init();
    if (!library_) {
        if (err)
            *err = "libass 初始化失败";
        return false;
    }
    ass_set_message_cb(library_, &messageCallback, this);
    // 内嵌字体的"提取"由我们自己通过 addFont 注册，避免 libass 往磁盘写文件。
    ass_set_extract_fonts(library_, 0);

    renderer_ = ass_renderer_init(library_);
    if (!renderer_) {
        if (err)
            *err = "libass 渲染器初始化失败";
        return false;
    }
    // 复杂排版（哈夫堡 + fribidi）才能正确渲染阿拉伯文/印度语系与竖排。
    ass_set_shaper(renderer_, ASS_SHAPING_COMPLEX);
    ass_set_hinting(renderer_, ASS_HINTING_NONE);
    // 应用系统字体（Windows: DirectWrite；其他平台由垫片注册字体文件）。
    applyFonts();
    return true;
}

void AssEngine::onLibassMessage(int level, const char* message)
{
    if (level > logLevel_)
        return;
    if (log_)
        log_(level, message ? std::string(message) : std::string());
}

bool AssEngine::addFont(const std::string& name, const void* data, size_t size)
{
    if (!library_ || !data || size == 0)
        return false;
    ass_add_font(library_, name.c_str(), static_cast<const char*>(data), int(size));
    fontCount_++;
    return true;
}

bool AssEngine::addFontFile(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return false;
    std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.empty())
        return false;
    return addFont(path, bytes.data(), bytes.size());
}

void AssEngine::applyFonts()
{
    if (!renderer_ || fontsConfigured_)
        return;
    fontsConfigured_ = true;
    // dfp=AUTODETECT：Windows 上走 DirectWrite 枚举系统字体；没有系统字体提供者时
    // libass 只用我们通过 addFont 注册的字体。
    ass_set_fonts(renderer_, nullptr, defaultFamily_.c_str(), ASS_FONTPROVIDER_AUTODETECT,
                  nullptr, 1);
}

void AssEngine::setDefaultFontFamily(const std::string& family)
{
    if (family.empty() || family == defaultFamily_)
        return;
    defaultFamily_ = family;
    if (renderer_)
        ass_set_fonts(renderer_, nullptr, defaultFamily_.c_str(), ASS_FONTPROVIDER_AUTODETECT,
                      nullptr, 0);
}

void AssEngine::applyFrameSize()
{
    if (!renderer_ || frameWidth_ <= 0 || frameHeight_ <= 0)
        return;
    ass_set_frame_size(renderer_, frameWidth_, frameHeight_);
    if (storageWidth_ > 0 && storageHeight_ > 0)
        ass_set_storage_size(renderer_, storageWidth_, storageHeight_);
    // 显示尺寸与存储尺寸的宽高比差异由 libass 内部通过 PAR 处理。
    ass_set_pixel_aspect(renderer_, 0.0);
}

void AssEngine::setFrameSize(int width, int height)
{
    if (width == frameWidth_ && height == frameHeight_)
        return;
    frameWidth_ = width;
    frameHeight_ = height;
    applyFrameSize();
}

void AssEngine::setStorageSize(int width, int height)
{
    if (width == storageWidth_ && height == storageHeight_)
        return;
    storageWidth_ = width;
    storageHeight_ = height;
    applyFrameSize();
}

bool AssEngine::loadHeader(const std::string& header, std::string* err)
{
    if (!library_) {
        if (err)
            *err = "libass 未初始化";
        return false;
    }
    if (header.empty()) {
        if (err)
            *err = "ASS 头部为空";
        return false;
    }
    if (track_)
        ass_free_track(track_);
    track_ = ass_new_track(library_);
    if (!track_) {
        if (err)
            *err = "创建 ASS 轨道失败";
        return false;
    }
    ass_process_codec_private(track_, header.data(), int(header.size()));
    eventCount_ = 0;
    applyFrameSize();
    configureTrack();
    return true;
}

bool AssEngine::loadScript(const std::string& script, std::string* err)
{
    if (!library_) {
        if (err)
            *err = "libass 未初始化";
        return false;
    }
    // ass_read_memory 会改写缓冲区，必须给它一份可写副本。
    std::vector<char> buf(script.begin(), script.end());
    ass_track* track = ass_read_memory(library_, buf.data(), buf.size(), nullptr);
    if (!track) {
        if (err)
            *err = "解析 ASS 脚本失败";
        return false;
    }
    if (track_) {
        // 换轨道前把事件数清零；新轨道已经带上全部事件。
        eventCount_ = int(track->n_events);
        ass_free_track(track_);
    } else {
        eventCount_ = int(track->n_events);
    }
    track_ = track;
    applyFrameSize();
    configureTrack();
    return true;
}

void AssEngine::configureTrack()
{
    if (!track_)
        return;
    // CJK 没有空格，靠默认的"按空格断行"根本切不开：长句会横着溢出画面。
    // 打开 Unicode 断行（libunibreak）才能按字符规则折行。
    if (ass_track_set_feature(track_, ASS_FEATURE_WRAP_UNICODE, 1) != 0 && log_)
        log_(2, "libass 不支持 Unicode 断行（未编译 libunibreak）");
}

void AssEngine::addEvent(const std::string& chunk, int64_t startMs, int64_t durationMs)
{
    if (!track_ || chunk.empty())
        return;
    ass_process_chunk(track_, chunk.data(), int(chunk.size()), startMs,
                      std::max<int64_t>(durationMs, 0));
    eventCount_++;
}

void AssEngine::flush()
{
    if (track_)
        ass_flush_events(track_);
    eventCount_ = 0;
}

bool AssEngine::render(int64_t nowMs, const SubtitleBitmap** out, bool* changed)
{
    if (!out)
        return false;
    *out = &cached_;
    if (changed)
        *changed = false;
    if (!renderer_ || !track_) {
        cached_.clear();
        cacheValid_ = false;
        return false;
    }

    int detect = 0;
    ASS_Image* head = ass_render_frame(renderer_, track_, nowMs, &detect);
    // 内容没变：直接复用上次合成结果（超采样位图有 4 倍像素，重合成很贵）。
    if (detect == 0 && cacheValid_) {
        if (changed)
            *changed = false;
        return true;
    }
    if (changed)
        *changed = true;
    cacheValid_ = true;

    if (!head) {
        cached_.clear();   // 当前无字幕
        return true;
    }

    int x0 = std::numeric_limits<int>::max();
    int y0 = x0;
    int x1 = std::numeric_limits<int>::min();
    int y1 = x1;
    for (ASS_Image* img = head; img; img = img->next) {
        if (img->w <= 0 || img->h <= 0 || !img->bitmap)
            continue;
        x0 = std::min(x0, img->dst_x);
        y0 = std::min(y0, img->dst_y);
        x1 = std::max(x1, img->dst_x + img->w);
        y1 = std::max(y1, img->dst_y + img->h);
    }
    if (x1 <= x0 || y1 <= y0) {
        cached_.clear();
        return true;
    }

    // 裁到显示区域，避免 libass 边界外的像素撑大纹理。
    if (frameWidth_ > 0 && frameHeight_ > 0) {
        x0 = std::max(x0, 0);
        y0 = std::max(y0, 0);
        x1 = std::min(x1, frameWidth_);
        y1 = std::min(y1, frameHeight_);
        if (x1 <= x0 || y1 <= y0) {
            cached_.clear();
            return true;
        }
    }

    const int w = x1 - x0;
    const int h = y1 - y0;
    scratch_.assign(size_t(w) * size_t(h) * 4, 0);


    // libass 的图层是「先画背景、后画前景」，逐层做 over 合成即可。
    for (ASS_Image* img = head; img; img = img->next) {
        if (img->w <= 0 || img->h <= 0 || !img->bitmap)
            continue;
        const int ox = img->dst_x - x0;
        const int oy = img->dst_y - y0;
        // ASS_Image.color 是 0xRRGGBBAA（alpha 取反）：低字节是不透明度，不是红色分量。
        // 实测：不透明白字的 color = 0xFFFFFF00，按 R 在低字节解会得到透明青色。
        const unsigned int color = img->color;
        const float cr = float((color >> 24) & 0xFF) / 255.0f;
        const float cg = float((color >> 16) & 0xFF) / 255.0f;
        const float cb = float((color >> 8) & 0xFF) / 255.0f;
        const float ca = float(255 - (color & 0xFF)) / 255.0f;

        for (int y = 0; y < img->h; y++) {
            const int dy = oy + y;
            if (dy < 0 || dy >= h)
                continue;
            const unsigned char* src = img->bitmap + size_t(y) * size_t(img->stride);
            uint8_t* dst = scratch_.data() + (size_t(dy) * size_t(w)) * 4;
            for (int x = 0; x < img->w; x++) {
                const int dx = ox + x;
                if (dx < 0 || dx >= w)
                    continue;
                const float cover = float(src[x]) / 255.0f;
                if (cover <= 0.0f)
                    continue;
                const float sa = ca * cover;
                uint8_t* px = dst + size_t(dx) * 4;
                const float da = float(px[3]) / 255.0f;
                const float outA = sa + da * (1.0f - sa);
                if (outA <= 0.0f)
                    continue;
                // 反预乘：像素存的是直通 alpha，便于 libplacebo 按 SRC_ALPHA 混合。
                const float inv = 1.0f / outA;
                const float dr = float(px[0]) / 255.0f * da;
                const float dg = float(px[1]) / 255.0f * da;
                const float db = float(px[2]) / 255.0f * da;
                px[0] = uint8_t(std::clamp(int((cr * sa + dr * (1.0f - sa)) * inv * 255.0f + 0.5f), 0, 255));
                px[1] = uint8_t(std::clamp(int((cg * sa + dg * (1.0f - sa)) * inv * 255.0f + 0.5f), 0, 255));
                px[2] = uint8_t(std::clamp(int((cb * sa + db * (1.0f - sa)) * inv * 255.0f + 0.5f), 0, 255));
                px[3] = uint8_t(std::clamp(int(outA * 255.0f + 0.5f), 0, 255));
            }
        }
    }

    cached_.x = x0;
    cached_.y = y0;
    cached_.width = w;
    cached_.height = h;
    cached_.pixels = std::move(scratch_);
    *out = &cached_;
    return true;
}

} // namespace cpap::pipeline


