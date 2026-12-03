// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/backend/mpv/mpv_preview_thumbnailer.h"

#include "cpap/core/log.h"

#include <mpv/client.h>
#include <mpv/render.h>

#include <QMetaObject>

#include <atomic>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace cpap {

namespace {

constexpr int kPreviewWidth = 320;
constexpr int kPreviewHeight = 180;

struct Request {
    qint64 positionMs = -1;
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

    void request(qint64 positionMs) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            request_.positionMs = positionMs;
            request_.valid = true;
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
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait_for(lock, std::chrono::milliseconds(200), [this] {
                    return quit_ || needLoad_ || request_.valid;
                });
                if (quit_) break;
                path = path_;
                req = request_;
                request_.valid = false;
                needLoad_ = false;
            }

            if (!path.isEmpty() && (path != loadedPath_ || !loaded_)) {
                if (!loadFile(path)) continue;
            }
            if (!loaded_) continue;

            if (req.positionMs >= 0) {
                renderAt(req.positionMs);
            }
        }

        teardown();
    }

    void prepare() {
        handle_ = mpv_create();
        if (!handle_) return;

        mpv_set_option_string(handle_, "vo", "libmpv");
        mpv_set_option_string(handle_, "hwdec", "no");         // 软件解码，避免抢占硬解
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
        mpv_set_option_string(handle_, "hr-seek", "yes");
        mpv_set_option_string(handle_, "vd-lavc-threads", "1");
        mpv_set_option_string(handle_, "cache", "no");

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

        // 等待文件加载完成（最多 5 秒）
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (std::chrono::steady_clock::now() < deadline) {
            mpv_event* ev = mpv_wait_event(handle_, 0.05);
            if (!ev) continue;
            if (ev->event_id == MPV_EVENT_FILE_LOADED) {
                loaded_ = true;
                loadedPath_ = path;
                mpv_set_property_string(handle_, "pause", "yes");
                return true;
            }
            if (ev->event_id == MPV_EVENT_END_FILE) break;
        }
        return false;
    }

    void renderAt(qint64 positionMs) {
        mpv_set_property_string(handle_, "pause", "yes");

        const double seconds = static_cast<double>(positionMs) / 1000.0;
        char timeText[32];
        std::snprintf(timeText, sizeof(timeText), "%.3f", seconds);
        mpv_set_property_string(handle_, "time-pos", timeText);

        // 等待新帧可用
        frameReady_ = false;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
        while (!frameReady_) {
            if (std::chrono::steady_clock::now() > deadline) return;
            mpv_wait_event(handle_, 0.01);
        }

        buffer_.resize(static_cast<size_t>(kPreviewWidth) * kPreviewHeight * 4);

        mpv_render_param renderParams[] = {
            {MPV_RENDER_PARAM_SW_SIZE, nullptr},   // 下面填
            {MPV_RENDER_PARAM_SW_FORMAT, const_cast<char*>("rgb0")},
            {MPV_RENDER_PARAM_SW_STRIDE, nullptr},
            {MPV_RENDER_PARAM_SW_POINTER, buffer_.data()},
            {MPV_RENDER_PARAM_INVALID, nullptr},
        };
        int size[2] = {kPreviewWidth, kPreviewHeight};
        int stride = kPreviewWidth * 4;
        renderParams[0].data = size;
        renderParams[2].data = &stride;

        if (mpv_render_context_render(render_, renderParams) < 0) return;

        QImage image(buffer_.data(), kPreviewWidth, kPreviewHeight, stride,
                     QImage::Format_RGBX8888);
        if (image.isNull()) return;

        const QImage copy = image.copy();
        const qint64 pos = positionMs;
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
    bool quit_ = false;
    bool needLoad_ = false;
    bool loaded_ = false;
    bool frameReady_ = false;

    QString path_;
    QString loadedPath_;
    Request request_;

    mpv_handle* handle_ = nullptr;
    mpv_render_context* render_ = nullptr;
    std::vector<uchar> buffer_;
};

MpvPreviewThumbnailer::MpvPreviewThumbnailer(QObject* parent) : QObject(parent) {
    worker_ = std::make_unique<Worker>(this);
    available_ = worker_->start();
    if (!available_) {
        cpap::logMessage(cpap::LogLevel::Debug, "cpap", "preview thumbnailer unavailable");
    }
}

MpvPreviewThumbnailer::~MpvPreviewThumbnailer() {
    worker_.reset();
}

void MpvPreviewThumbnailer::openFile(const QString& path) {
    if (worker_) worker_->openFile(path);
}

void MpvPreviewThumbnailer::requestFrame(qint64 positionMs) {
    if (worker_) worker_->request(positionMs);
}

} // namespace cpap
