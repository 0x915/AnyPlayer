// SPDX-License-Identifier: LGPL-2.1-or-later
//
// libass 封装（跨平台，唯一实现）。
//
// 职责边界：
//   · 输入：ASS 头部 + 事件（Matroska 的 ASS 包格式）、内嵌字体、显示尺寸
//   · 输出：一帧 RGBA8 字幕位图（贴合字幕包围盒，避免整屏上传）
//   · 不管：样式解析、排版、动画、特效、字形回退——全部交给 libass
//
// 线程约定：AssEngine 只能在一个线程里用（本工程是场景图渲染线程）。
// 事件由解码线程投递，跨线程交接在 NativePlayer 里完成。
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "cpap/pipeline/subtitle.h"

struct ass_library;
struct ass_renderer;
struct ass_track;

namespace cpap::pipeline {

class AssEngine {
public:
    using LogSink = std::function<void(int level, const std::string& message)>;

    AssEngine();
    ~AssEngine();

    AssEngine(const AssEngine&) = delete;
    AssEngine& operator=(const AssEngine&) = delete;

    bool init(std::string* err);
    bool valid() const { return library_ != nullptr && renderer_ != nullptr; }

    void setLogSink(LogSink sink) { log_ = std::move(sink); }
    /// libass 的日志（字体回退、脚本错误）会走到这里。
    void setLogLevel(int level) { logLevel_ = level; }

    /// 注册内嵌字体（mkv 附件）。可在任意时刻调用，必须在首次渲染前完成。
    bool addFont(const std::string& name, const void* data, size_t size);
    /// 注册磁盘上的字体文件（系统字体垫片用）。
    bool addFontFile(const std::string& path);

    /// 用一份 ASS 头部建立（或替换）轨道：内嵌 ASS 轨道的 CodecPrivate，或明文样式头。
    bool loadHeader(const std::string& header, std::string* err);
    /// 用整份 ASS 脚本建立（或替换）轨道：外部 .ass 文件、或明文轨道重建样式。
    bool loadScript(const std::string& script, std::string* err);
    /// 追加一条事件（Matroska 的 ASS 包格式）。
    void addEvent(const std::string& chunk, int64_t startMs, int64_t durationMs);
    /// seek 后丢弃已缓冲的事件，等待从关键帧重新投递。
    void flush();
    bool hasTrack() const { return track_ != nullptr; }
    int eventCount() const { return eventCount_; }

    /// 显示区域（= 视频在窗口里的显示尺寸）与视频存储尺寸。
    void setFrameSize(int width, int height);
    void setStorageSize(int width, int height);

    /// 渲染 nowMs 时刻的字幕。*out 指向内部缓存（不要长期持有）：
    /// libass 报告画面未变时直接返回上次结果，不重复合成。
    /// changed 为真表示这一帧的位图内容与上一帧不同。
    bool render(int64_t nowMs, const SubtitleBitmap** out, bool* changed);

    /// 兜底字体族（明文样式之外的 ASS 轨道缺字体时使用）。
    void setDefaultFontFamily(const std::string& family);

    /// libass 日志回调（供 init 里的 C 回调转发）。
    void onLibassMessage(int level, const char* message);

private:
    void applyFonts();
    void applyFrameSize();
    void configureTrack();

    ass_library* library_ = nullptr;
    ass_renderer* renderer_ = nullptr;
    ass_track* track_ = nullptr;

    LogSink log_;
    int logLevel_ = 2;   ///< 0=quiet 1=error 2=warn 3=info 4=debug（libass 的 level）
    int fontCount_ = 0;
    int eventCount_ = 0;

    std::string defaultFamily_ = "sans-serif";
    bool fontsConfigured_ = false;

    int frameWidth_ = 0;
    int frameHeight_ = 0;
    int storageWidth_ = 0;
    int storageHeight_ = 0;

    std::vector<uint8_t> scratch_;
    SubtitleBitmap cached_;      ///< 上一次合成结果（内容未变时复用）
    bool cacheValid_ = false;
};

} // namespace cpap::pipeline
