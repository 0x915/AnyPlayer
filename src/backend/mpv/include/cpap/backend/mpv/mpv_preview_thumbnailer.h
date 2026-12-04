// SPDX-License-Identifier: LGPL-2.1-or-later
// 独立于播放实例的“缩略图解码器”：用第二路 libmpv + 软件渲染取帧，
// 供进度条悬停预览使用（不干扰正在播放的视频）。
#pragma once

#include <QImage>
#include <QObject>
#include <QString>

#include <memory>

namespace cpap {

class MpvPreviewThumbnailer : public QObject {
    Q_OBJECT
public:
    explicit MpvPreviewThumbnailer(QObject* parent = nullptr);
    ~MpvPreviewThumbnailer() override;

    /// 第二路解码是否可用（未启动时先按可用计，启动失败会置 false）。
    bool available() const { return available_; }

    /// 打开一个文件（只支持本地路径）。重复调用同一路径无开销。
    /// 注意：真正解码器在第一次 requestFrame 时才创建（延迟初始化）。
    void openFile(const QString& path);

    /// 请求某一时刻的缩略图；请求会被合并，只处理最新一次。
    /// exact=true 时精确到帧（较慢），false 时只到关键帧（很快）。
    void requestFrame(qint64 positionMs, bool exact = true);

signals:
    void frameReady(const QImage& image, qint64 positionMs);
    /// 延迟初始化结果（失败时上层应关闭缩略图预览）。
    void availabilityChanged(bool available);

private:
    class Worker;

    void ensureWorker();

    std::unique_ptr<Worker> worker_;
    QString pendingPath_;
    bool available_ = true;
};

} // namespace cpap
