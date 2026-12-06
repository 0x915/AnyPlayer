// SPDX-License-Identifier: LGPL-2.1-or-later
#include "backend/native/preview_thumbnailer.h"

#include <QDebug>
#include <QMetaObject>

#include <chrono>

#include "pipeline/ffmpeg/frame_grabber.h"

namespace cpap::backend {

namespace {
// 预览气泡最大也就 200px 高；多解一点让高 DPI 下不至于糊。
constexpr int kThumbHeight = 240;
// 这么久没有预览请求就释放第二路解码器：4K HEVC 的参考帧缓冲能有几百 MB。
constexpr auto kIdleRelease = std::chrono::seconds(20);
} // namespace

PreviewThumbnailer::PreviewThumbnailer(QObject* parent) : QObject(parent) {}

PreviewThumbnailer::~PreviewThumbnailer()
{
    shutdown();
}

void PreviewThumbnailer::ensureThread()
{
    if (thread_.joinable())
        return;
    stop_ = false;
    thread_ = std::thread(&PreviewThumbnailer::workerLoop, this);
}

void PreviewThumbnailer::shutdown()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
        hasRequest_ = false;
    }
    cv_.notify_all();
    if (thread_.joinable())
        thread_.join();
}

void PreviewThumbnailer::openFile(const QString& path)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        openedPath_ = path;
        hasRequest_ = false;
        request_ = Request{};
    }
    ensureThread();
    // 唤醒工作线程：换片时立刻放掉上一部片子的解码器。
    cv_.notify_all();
}

void PreviewThumbnailer::requestFrame(qint64 positionMs, bool exact, int pixelHeight)
{
    if (positionMs < 0)
        return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // 只保留最新的请求：快速划过进度条时不要排队解一堆帧。
        request_.positionMs = positionMs;
        request_.exact = exact;
        request_.pixelHeight = pixelHeight > 0 ? pixelHeight : kThumbHeight;
        hasRequest_ = true;
    }
    ensureThread();
    cv_.notify_all();
}

void PreviewThumbnailer::workerLoop()
{
    for (;;) {
        QString desired;
        Request req;
        bool haveRequest = false;

        {
            std::unique_lock<std::mutex> lock(mutex_);
            const bool signaled =
                cv_.wait_for(lock, kIdleRelease, [this] { return stop_ || hasRequest_; });
            if (stop_)
                break;
            desired = openedPath_;
            if (!signaled) {
                lock.unlock();
                // 空闲超时：释放解码器；下次预览时再按当前文件打开。
                releaseGrabber();
                grabberPath_.clear();
                continue;
            }
            if (hasRequest_) {
                req = request_;
                hasRequest_ = false;
                haveRequest = true;
            }
        }

        // 换片：丢掉上一部片子的解码器（不改变「能否预览」）。
        if (desired != grabberPath_) {
            releaseGrabber();
            grabberPath_.clear();
        }

        if (!haveRequest || desired.isEmpty())
            continue;

        if (!grabber_) {
            // 懒打开：打开前把请求放回去，成功后在下一轮立刻处理。
            // 这样从不悬停预览的用户完全不为第二路解码器付内存。
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (!hasRequest_) {   // 期间没有更新的请求 → 用本轮这个
                    request_ = req;
                    hasRequest_ = true;
                }
            }
            if (openGrabber(desired))
                grabberPath_ = desired;
            continue;
        }

        const qint64 positionMs = req.positionMs;
        // 输出高度跟气泡的实际像素高度一致；否则 Qt 会把小图放大，预览发虚。
        grabber_->setTargetHeight(req.pixelHeight);
        pipeline::GrabbedImage image;
        std::string err;
        const bool ok = grabber_->grab(positionMs, req.exact, &image, &err);
        if (!ok && !err.empty())
            qInfo("[cpap] 预览取帧失败（%lldms）：%s", (long long)positionMs, err.c_str());

        if (ok && image.valid()) {
            // 复制成 QImage（owned），避免把工作线程的缓冲带到 UI 线程。
            QImage frame(image.bgra.data(), image.width, image.height, image.stride,
                         QImage::Format_RGB32);
            const QImage copy = frame.copy();
            QMetaObject::invokeMethod(
                this, [this, copy, positionMs] { emit frameReady(copy, positionMs); },
                Qt::QueuedConnection);
        }
    }
}

bool PreviewThumbnailer::openGrabber(const QString& path)
{
    auto fresh = std::make_unique<pipeline::FrameGrabber>();
    std::string err;
    const bool ok = fresh->open(path.toStdString(), kThumbHeight, &err);
    if (!ok)
        qInfo("[cpap] 预览解码器不可用（%s）：%s", qUtf8Printable(path), err.c_str());

    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        grabber_ = ok ? std::move(fresh) : nullptr;
        changed = available_ != ok;
        available_ = ok;
    }
    if (changed)
        QMetaObject::invokeMethod(this, [this, ok] { emit availabilityChanged(ok); },
                                  Qt::QueuedConnection);
    return ok;
}

void PreviewThumbnailer::releaseGrabber()
{
    // 只回收解码器；「能否预览」不变（文件本身没问题，重开即可）。
    grabber_.reset();
}

} // namespace cpap::backend
