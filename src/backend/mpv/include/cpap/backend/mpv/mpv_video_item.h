// SPDX-License-Identifier: LGPL-2.1-or-later
// v0.1 视频呈现：mpv render API → Qt OpenGL FBO。
// 8-bit SDR，UI 可自由叠加（见 doc/06、ADR-007）。
#pragma once

#include <QQuickFramebufferObject>

struct mpv_handle;
struct mpv_render_context;

namespace cpap {

class MpvPlayer;

class MpvVideoItem : public QQuickFramebufferObject {
    Q_OBJECT
    Q_PROPERTY(QObject* source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(bool hasVideo READ hasVideo NOTIFY hasVideoChanged)
public:
    explicit MpvVideoItem(QQuickItem* parent = nullptr);
    ~MpvVideoItem() override;

    QQuickFramebufferObject::Renderer* createRenderer() const override;

    QObject* source() const { return sourceObject_; }
    void setSource(QObject* source);

    MpvPlayer* player() const { return player_; }

    bool hasVideo() const { return hasVideo_; }
    void setHasVideo(bool value);

signals:
    void sourceChanged();
    void hasVideoChanged();

private:
    QObject* sourceObject_ = nullptr;
    MpvPlayer* player_ = nullptr;
    bool hasVideo_ = false;
};

class MpvRenderer : public QQuickFramebufferObject::Renderer {
public:
    explicit MpvRenderer(MpvVideoItem* item);
    ~MpvRenderer() override;

    void render() override;
    void synchronize(QQuickFramebufferObject* item) override;

    MpvVideoItem* item() const { return item_; }

private:
    void ensureContext();

    MpvVideoItem* item_ = nullptr;
    mpv_handle* mpv_ = nullptr;
    mpv_render_context* ctx_ = nullptr;
    QSize size_;
};

} // namespace cpap
