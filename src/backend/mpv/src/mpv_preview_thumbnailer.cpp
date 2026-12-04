// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/backend/mpv/mpv_preview_thumbnailer.h"

#include "cpap/core/log.h"

#include <mpv/client.h>
#include <mpv/render.h>

#include <QDateTime>
#include <QMetaObject>

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace cpap {

namespace {

constexpr int kPreviewTargetHeight = 96;
constexpr int kPreviewMaxWidth = 320;

struct Request {
    qint64 positionMs = -1;
    bool exact = true;
    bool valid = false;
};

} // namespace

class MpvPreviewThumbnailer::Worker {
public:
    explicit Worker(MpvPreviewThumbnailer* owner) : owner_(owner) {}

    ~Worker() { stop(); }

    bool start() {
        thread_ = std::thread([this] { run(); });
        // 等待初始化结果
        std::unique_lock<std::mutex> lock(mutex_);
        readyCv_.wait_for(lock, std::chrono::seconds(5), [this] { return initDone_; });
        return ok_;
    }

    void stop() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            quit_ = true;
        }
        cv_.notify_all();
        if (thread_.joinable()) thread_.join();
    }

    void openFile(const QString& path) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (path == path_) return;
            path_ = path;
            needLoad_ = true;
        }
        cv_.notify_all();
    }

    void request(qint64 positionMs, bool exact) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            request_.positionMs = positionMs;
            request_.exact = exact;
            request_.valid = true;
            // 加载失败后不要频繁重试，最多 30 秒后再试一次
            if (!loaded_ && !failedPath_.isEmpty() && failedPath_ == path_
                && std::chrono::steady_clock::now() - failedAt_ >= std::chrono::seconds(30)) {
                needLoad_ = true;
                failedPath_.clear();
            }
        }
        cv_.notify_all();
    }

private:
    void run() {
        prepare();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            initDone_ = true;
        }
        readyCv_.notify_all();
        if (!ok_) return;

        while (true) {
            QString path;
            Request req;
            bool needLoad = false;
            bool hasRequest = false;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait_for(lock, std::chrono::milliseconds(200), [this] {
                    return quit_ || needLoad_ || request_.valid;
                });
                if (quit_) break;
                path = path_;
                req = request_;
                hasRequest = request_.valid;
                needLoad = needLoad_;
                request_.valid = false;
                needLoad_ = false;
            }

            // 只有「新路径到达」才加载一次。以前写成 path != loadedPath_ 判断，
            // 一旦加载失败（慢速/网络源、第二个解码器打开失败），就会每 200ms
            // 重新 loadfile 一次：每次都会拉起一整套解码线程，表现为空闲也占满
            // 好几个核。失败后等 30 秒或换文件再重试。
            if (needLoad && !path.isEmpty()) {
                if (!loadFile(path)) {
                    failedPath_ = path;
                    failedAt_ = std::chrono::steady_clock::now();
                    cpap::logMessage(cpap::LogLevel::Warning, "cpap",
                                     ("preview load failed (preview paused): "
                                      + path.toUtf8().toStdString()).c_str());
                }
            }
            if (!loaded_) continue;

            // 关键：只有真的来了新请求才取帧。以前这里不看 valid，
            // 结果每 200ms 把上一次请求重做一遍——鼠标在进度条上停过一次之后，
            // 第二路解码器就会永远 seek + 软解，空闲也持续吃 1~2.5 个核。
            if (hasRequest && req.positionMs >= 0) {
                renderAt(req.positionMs, req.exact);
            }
        }
        teardown();
    }

    void prepare() {
        handle_ = mpv_create();
        if (!handle_) return;

        mpv_set_option_string(handle_, "vo", "libmpv");
        mpv_set_option_string(handle_, "hwdec", "no");         // 不占用主实例的硬件解码器
        mpv_set_option_string(handle_, "ao", "null");
        mpv_set_option_string(handle_, "audio", "no");
        mpv_set_option_string(handle_, "video", "yes");
        mpv_set_option_string(handle_, "pause", "yes");
        mpv_set_option_string(handle_, "idle", "yes");
        mpv_set_option_string(handle_, "keep-open", "yes");
        mpv_set_option_string(handle_, "terminal", "no");
        mpv_set_option_string(handle_, "config", "no");
        mpv_set_option_string(handle_, "osc", "no");
        mpv_set_option_string(handle_, "osd-level", "0");
        mpv_set_option_string(handle_, "hr-seek", "no");
        mpv_set_option_string(handle_, "vd-lavc-threads", "0");
        mpv_set_option_string(handle_, "vd-lavc-skiploopfilter", "all");
        mpv_set_option_string(handle_, "cache", "yes");          // 网络/慢盘源需要缓存，否则加载容易超时
        mpv_set_option_string(handle_, "demuxer-max-bytes", "32MiB");

        if (mpv_initialize(handle_) < 0) {
            mpv_destroy(handle_);
            handle_ = nullptr;
            return;
        }

        mpv_render_param params[] = {
            {MPV_RENDER_PARAM_API_TYPE, const_cast<char*>(MPV_RENDER_API_TYPE_SW)},
            {MPV_RENDER_PARAM_INVALID, nullptr},
        };
        if (mpv_render_context_create(&render_, handle_, params) < 0) {
            mpv_terminate_destroy(handle_);
            handle_ = nullptr;
            return;
        }

        mpv_render_context_set_update_callback(render_, &Worker::onUpdate, this);
        ok_ = true;
        cpap::logMessage(cpap::LogLevel::Debug, "cpap", "preview thumbnailer ready");
    }

    static void onUpdate(void* ctx) {
        auto* self = static_cast<Worker*>(ctx);
        self->frameReady_ = true;
    }

    bool loadFile(const QString& path) {
        loaded_ = false;
        loadedPath_.clear();
        frameReady_ = false;

        const QByteArray utf8 = path.toUtf8();
        const char* cmd[] = {"loadfile", utf8.constData(), "replace", nullptr};
        if (mpv_command(handle_, cmd) < 0) return false;

        // 等待文件加载完成（最多 15 秒；网络源/大文件可能较慢）
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (std::chrono::steady_clock::now() < deadline) {
            mpv_event* ev = mpv_wait_event(handle_, 0.05);
            if (!ev) continue;
            if (ev->event_id == MPV_EVENT_FILE_LOADED) {
                loaded_ = true;
                loadedPath_ = path;
                mpv_set_property_string(handle_, "pause", "yes");

                // 记录画面宽高比，缩略图按原比例输出（避免出现黑边）
                int64_t vw = 0, vh = 0;
                if (mpv_get_property(handle_, "width", MPV_FORMAT_INT64, &vw) == 0
                    && mpv_get_property(handle_, "height", MPV_FORMAT_INT64, &vh) == 0
                    && vw > 0 && vh > 0) {
                    aspect_ = static_cast<double>(vw) / static_cast<double>(vh);
                }
                return true;
            }
            if (ev->event_id == MPV_EVENT_END_FILE) break;
        }
        return false;
    }

    /// 精确 seek 到 target 秒，并确认画面真的到了那里。
    ///
    /// 快速连划时 mpv 会中止上一个 seek，被中止的 seek 也会发 PLAYBACK_RESTART，
    /// 如果直接拿它当完成信号，就会把上一帧当成新位置渲染出来 —— 表现为
    /// “停在 03:26.5 却显示着 03:1x 的画面”。所以这里用 time-pos 校验：
    /// 位置不对就继续等下一个 restart，最多重发一次 seek。
    bool seekAndSettle(double target, bool exact) {
        const double tolLow = exact ? 0.35 : 15.0;
        const double tolHigh = 0.35;

        for (int attempt = 0; attempt < 2; ++attempt) {
            // 清掉上一次（可能被中止的）seek 残留事件
            while (true) {
                mpv_event* ev = mpv_wait_event(handle_, 0);
                if (!ev || ev->event_id == MPV_EVENT_NONE) break;
                if (ev->event_id == MPV_EVENT_END_FILE) return false;
            }

            char timeText[32];
            std::snprintf(timeText, sizeof(timeText), "%.3f", target);
            const char* cmd[] = {"seek", timeText,
                                 exact ? "absolute+exact" : "absolute+keyframes", nullptr};
            if (mpv_command(handle_, cmd) < 0) return false;

            const auto deadline = std::chrono::steady_clock::now()
                                  + std::chrono::milliseconds(3000);
            while (std::chrono::steady_clock::now() < deadline) {
                mpv_event* ev = mpv_wait_event(handle_, 0.02);
                if (!ev) continue;
                if (ev->event_id == MPV_EVENT_END_FILE) return false;
                if (ev->event_id != MPV_EVENT_PLAYBACK_RESTART) continue;

                double pos = -1.0;
                if (mpv_get_property(handle_, "time-pos", MPV_FORMAT_DOUBLE, &pos) < 0) continue;
                const bool reached = exact
                    ? (pos >= target - tolLow && pos <= target + tolHigh)
                    : (pos <= target + tolHigh && pos >= target - tolLow);
                if (reached) return true;
                // 否则说明拿到的是被中止的那次 seek 的 restart，继续等
            }
        }
        return false;
    }

    void renderAt(qint64 positionMs, bool exact) {
        mpv_set_property_string(handle_, "pause", "yes");

        const double seconds = static_cast<double>(positionMs) / 1000.0;
        if (!seekAndSettle(seconds, exact)) {
            // 没能确认到位就不交付，宁可保留上一张也不要显示错位置
            return;
        }

        // 等这一帧真正交给 VO（update 回调置位 frameReady_）
        frameReady_ = false;
        const auto frameDeadline = std::chrono::steady_clock::now()
                                   + std::chrono::milliseconds(600);
        while (!frameReady_ && std::chrono::steady_clock::now() < frameDeadline)
            mpv_wait_event(handle_, 0.01);

        int height = kPreviewTargetHeight;
        int width = static_cast<int>(std::lround(height * aspect_));
        if (width > kPreviewMaxWidth) {
            width = kPreviewMaxWidth;
            height = static_cast<int>(std::lround(width / aspect_));
        }
        width = std::max(2, width);
        height = std::max(2, height);

        buffer_.resize(static_cast<size_t>(width) * height * 4);

        mpv_render_param renderParams[] = {
            {MPV_RENDER_PARAM_SW_SIZE, nullptr},   // 下面填
            {MPV_RENDER_PARAM_SW_FORMAT, const_cast<char*>("rgb0")},
            {MPV_RENDER_PARAM_SW_STRIDE, nullptr},
            {MPV_RENDER_PARAM_SW_POINTER, buffer_.data()},
            {MPV_RENDER_PARAM_INVALID, nullptr},
        };
        int size[2] = {width, height};
        int stride = width * 4;
        renderParams[0].data = size;
        renderParams[2].data = &stride;

        if (mpv_render_context_render(render_, renderParams) < 0) return;

        QImage image(buffer_.data(), width, height, stride, QImage::Format_RGBX8888);
        if (image.isNull()) return;

        // 报告「真实帧时间」而不是请求时间：关键帧 seek 会落在关键帧上，
        // UI 上显示的时间因此就是这一帧的实际时间戳，也天然体现出采样粒度。
        qint64 actualMs = positionMs;
        double actualPos = 0.0;
        if (mpv_get_property(handle_, "time-pos", MPV_FORMAT_DOUBLE, &actualPos) >= 0)
            actualMs = static_cast<qint64>(std::llround(actualPos * 1000.0));

        const QImage copy = image.copy();
        const qint64 pos = actualMs;
        QMetaObject::invokeMethod(owner_, [owner = owner_, copy, pos] {
            emit owner->frameReady(copy, pos);
        }, Qt::QueuedConnection);
    }

    void teardown() {
        if (render_) {
            mpv_render_context_set_update_callback(render_, nullptr, nullptr);
            mpv_render_context_free(render_);
            render_ = nullptr;
        }
        if (handle_) {
            mpv_terminate_destroy(handle_);
            handle_ = nullptr;
        }
    }

    MpvPreviewThumbnailer* owner_ = nullptr;

    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::condition_variable readyCv_;

    bool initDone_ = false;
    bool ok_ = false;
    bool quit_ = false;    bool needLoad_ = false;
    bool loaded_ = false;
    bool frameReady_ = false;
    double aspect_ = 16.0 / 9.0;

    QString path_;
    QString loadedPath_;
    QString failedPath_;
    std::chrono::steady_clock::time_point failedAt_{};
    Request request_;

    mpv_handle* handle_ = nullptr;
    mpv_render_context* render_ = nullptr;
    std::vector<uchar> buffer_;
};

MpvPreviewThumbnailer::MpvPreviewThumbnailer(QObject* parent) : QObject(parent) {
    // 不在构造时就启动第二路 libmpv：只有真正请求缩略图（悬停/拖动进度条）时才初始化，
    // 没用过预览的使用者不需要为它多跑一个解码器实例与若干线程。
}

MpvPreviewThumbnailer::~MpvPreviewThumbnailer() {
    worker_.reset();
}

void MpvPreviewThumbnailer::ensureWorker() {
    if (worker_ || !available_) return;
    worker_ = std::make_unique<Worker>(this);
    const bool ok = worker_->start();
    if (!ok) {
        worker_.reset();
        available_ = false;
        cpap::logMessage(cpap::LogLevel::Debug, "cpap", "preview thumbnailer unavailable");
    }
    if (!ok) emit availabilityChanged(false);
    if (ok && !pendingPath_.isEmpty()) worker_->openFile(pendingPath_);
}

void MpvPreviewThumbnailer::openFile(const QString& path) {
    pendingPath_ = path;
    if (!worker_) return;   // 延迟到第一次 requestFrame
    worker_->openFile(path);
}

void MpvPreviewThumbnailer::requestFrame(qint64 positionMs, bool exact) {
    // 不做“超速就丢掉”的限流：请求在 worker 里本来就是「只保留最新一次」，
    // 而丢请求会让“快速划动后停在某点”永远看到上一张旧图。
    // CPU 安全性靠 worker 的串行取帧 + 合并最新请求来保证。
    if (!worker_) {
        ensureWorker();
        if (!worker_) return;
    }
    worker_->request(positionMs, exact);
}

} // namespace cpap

