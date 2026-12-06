// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 进度条预览缩略图（NativePipeline 版）。
//
// 与主播放完全解耦：自己的 FfmpegDemuxer + 解码器 + 工作线程，因此悬停拖动预览
// 不会影响正在播放的画面与音频。请求按「最后一次」合并：鼠标快速划过时只解最新的
// 那一帧，不会排队堆积。
#pragma once

#include <QImage>
#include <QObject>
#include <QString>

#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

namespace cpap::pipeline {
class FrameGrabber;
}

class QThread;

namespace cpap::backend {

class PreviewThumbnailer : public QObject {
    Q_OBJECT

public:
    explicit PreviewThumbnailer(QObject* parent = nullptr);
    ~PreviewThumbnailer() override;

    /// 缩略图解码器是否可用（已成功打开过媒体）。
    bool available() const { return available_; }

public slots:
    /// 换片：重建第二路解码器（在不同线程里做，不阻塞 UI）。
    void openFile(const QString& path);
    /// 请求 positionMs 处的缩略图；exact=false 时允许返回最近的关键帧。
    void requestFrame(qint64 positionMs, bool exact, int pixelHeight);
    /// 停止工作线程（应用退出时调用）。
    void shutdown();

signals:
    /// 缩略图就绪（UI 线程）。
    void frameReady(const QImage& frame, qint64 positionMs);
    /// 可用性变化（打不开时 UI 显示「预览不可用」）。
    void availabilityChanged(bool available);

private:
    void ensureThread();
    void workerLoop();
    /// 打开第二路解码器（仅工作线程调用）；成功时更新可用性并返回 true。
    bool openGrabber(const QString& path);
    /// 空闲回收：只释放解码器，不改变「是否可以预览」。
    void releaseGrabber();

    struct Request {
        qint64 positionMs = -1;
        bool exact = true;
        int pixelHeight = 240;   ///< 目标高度（物理像素），与预览气泡一致
    };

    std::unique_ptr<pipeline::FrameGrabber> grabber_;   ///< 仅工作线程访问

    std::thread thread_;
    std::mutex mutex_;
    std::condition_variable cv_;
    bool stop_ = false;

    QString openedPath_;           ///< 当前片子的路径（工作线程据此懒打开/换片）
    QString grabberPath_;          ///< 解码器当前对应的文件（仅工作线程访问）
    bool hasRequest_ = false;
    Request request_;

    bool available_ = false;
};

} // namespace cpap::backend
