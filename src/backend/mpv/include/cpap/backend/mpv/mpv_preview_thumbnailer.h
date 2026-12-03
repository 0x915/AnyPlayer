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

    /// 第二路解码是否可用（初始化失败时为 false）。
    bool available() const { return available_; }

    /// 打开一个文件（只支持本地路径）。重复调用同一路径无开销。
    void openFile(const QString& path);

    /// 请求某一时刻的缩略图；请求会被合并，只处理最新一次。
    void requestFrame(qint64 positionMs);

signals:
    void frameReady(const QImage& image, qint64 positionMs);

private:
    class Worker;

    std::unique_ptr<Worker> worker_;
    bool available_ = true;
};

} // namespace cpap
