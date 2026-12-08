// SPDX-License-Identifier: LGPL-2.1-or-later
// 进程内 HTTP 输入接口：把 JSON 转成 Qt 事件，复用真实输入路径。
#pragma once

#include "cpap/input/input_event.h"

#include <QElapsedTimer>
#include <QEvent>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QPointF>
#include <QString>
#include <QTcpServer>
#include <QTimer>
#include <QVector>

class QTcpSocket;
class QQuickWindow;
class QPointingDevice;

namespace cpap {

class AppController;
class InputRouter;
class RemoteControl;
class RemoteCursorModel;

class HttpInputServer : public QObject {
    Q_OBJECT
public:
    HttpInputServer(InputRouter* router, AppController* controller,
                    RemoteControl* control, QQuickWindow* mainWindow,
                    QObject* parent = nullptr);
    ~HttpInputServer() override;

    bool start(quint16 port, const QString& token, const QString& bindAddress,
               QString* error = nullptr);
    void stop();
    quint16 port() const { return server_.serverPort(); }

private:
    struct HttpRequest {
        QByteArray method;
        QByteArray path;
        QByteArray query;
        QHash<QByteArray, QByteArray> headers;
        QByteArray body;
    };

    void onNewConnection();
    void onReadyRead(QTcpSocket* socket);
    void handleRequest(QTcpSocket* socket, const HttpRequest& request);
    void sendJson(QTcpSocket* socket, int status, const QJsonObject& body);
    void sendBinary(QTcpSocket* socket, int status, const QByteArray& contentType,
                    const QByteArray& payload);
    void sendError(QTcpSocket* socket, int status, const QString& code,
                   const QString& message);
    bool authorized(const HttpRequest& request) const;
    bool hostAllowed(const HttpRequest& request) const;
    bool originAllowed(const HttpRequest& request) const;

    QJsonObject handleState() const;
    void autoLockForInput(const QJsonObject& body) const;
    QJsonObject handleAction(const QJsonObject& body, int* status) const;
    /// POST /v1/scale {"scale": 1.75}：模拟「UI 缩放值」变化（0 = 跟随系统 DPR）。
    QJsonObject handleScale(const QJsonObject& body, int* status) const;
    /// POST /v1/language {"language": "zh_CN"}：切换界面语言。
    QJsonObject handleLanguage(const QJsonObject& body, int* status) const;
    /// 直接打开媒体（等价于界面里"打开文件"选中之后的那一步）。
    QJsonObject handleOpen(const QJsonObject& body, int* status) const;
    QJsonObject handleKey(const QJsonObject& body, int* status) const;
    QJsonObject handlePointer(const QJsonObject& body, int* status);
    QJsonObject handleWheel(const QJsonObject& body, int* status) const;
    QJsonObject handleGamepad(const QJsonObject& body, int* status) const;
    QJsonObject handleGesture(const QJsonObject& body, int* status);
    QJsonObject handleBatch(const QJsonObject& body, int* status);
    QJsonObject handleText(const QJsonObject& body, int* status) const;
    QJsonObject handleLock(const QJsonObject& body, int* status) const;
    QJsonObject handleUnlock(const QJsonObject& body, int* status) const;
    QJsonObject handleHeartbeat(const QJsonObject& body, int* status) const;

    QQuickWindow* windowForId(const QString& id) const;
    QString windowId(QQuickWindow* window) const;
    QJsonObject windowJson(QQuickWindow* window) const;
    QJsonArray windowsJson() const;
    QJsonArray scopesJson() const;
    QJsonObject controlJson() const;
    QJsonObject catalogJson() const;
    QJsonObject resultJson() const;

    RemoteCursorModel* cursorFor(QQuickWindow* window) const;
    QPointF targetPoint(const QJsonObject& target, QQuickWindow** window,
                        bool* ok) const;
    QPointF scopeCenter(const QString& scopeId, QQuickWindow* window) const;

    void sendMouse(QQuickWindow* window, QEvent::Type type, const QPointF& pos,
                   Qt::MouseButton button, Qt::MouseButtons buttons,
                   Qt::KeyboardModifiers mods, const QString& device,
                   uint64_t timeMs, InputOrigin origin = InputOrigin::Remote) const;
    void sendKey(QQuickWindow* window, QEvent::Type type, int key,
                 Qt::KeyboardModifiers mods, const QString& text, bool repeat,
                 uint64_t timeMs, InputOrigin origin = InputOrigin::Remote) const;
    /// 指针事件统一入口：touch 走真正的 QTouchEvent，鼠标/笔走 QMouseEvent。
    void sendPointerStep(QQuickWindow* window, InputPhase phase, const QPointF& pos,
                         const QString& device, uint64_t timeMs,
                         Qt::MouseButton button = Qt::LeftButton,
                         Qt::MouseButtons buttons = Qt::LeftButton,
                         Qt::KeyboardModifiers mods = Qt::NoModifier,
                         InputOrigin origin = InputOrigin::Remote) const;
    /// 合成触摸设备（单例，保证同一序列的 device 一致）。
    const QPointingDevice* touchDevice() const;

    void sendWheel(QQuickWindow* window, const QPointF& pos, int dx, int dy,
                   Qt::KeyboardModifiers mods, uint64_t timeMs,
                   InputOrigin origin = InputOrigin::Remote) const;
    void sendInputMethod(QQuickWindow* window, const QString& text,
                         InputOrigin origin = InputOrigin::Remote) const;

    void expandTap(QQuickWindow* window, const QPointF& pos, const QString& device,
                   uint64_t timeMs) const;
    void expandDoubleTap(QQuickWindow* window, const QPointF& pos,
                         const QString& device, uint64_t timeMs) const;
    void expandLongPress(QQuickWindow* window, const QPointF& pos,
                         const QString& device, uint64_t timeMs);
    void expandDrag(QQuickWindow* window, const QPointF& from,
                    const QVector<QPointF>& via, const QPointF& to,
                    int durationMs, const QString& device, uint64_t timeMs);
    void updateCursor(QQuickWindow* window, const QPointF& pos,
                      const QString& device, InputPhase phase,
                      uint64_t timeMs) const;

    /// 轨迹上的一步。press/release 只出现在首尾。
    struct PointerStep {
        uint64_t atMs = 0;
        QPointF pos;
        bool press = false;
        bool release = false;
        /// pos 为屏幕全局坐标（拖动时窗口可能移动，需要每步重新折算）。
        bool global = false;
    };

    /// 把折线 [from, via..., to] 按 durationMs 采样成等间隔事件序列。
    static QVector<PointerStep> buildPath(const QPointF& from,
                                          const QVector<QPointF>& via,
                                          const QPointF& to, int durationMs,
                                          bool press, bool release,
                                          uint64_t startMs);
    /// 沿轨迹执行：paced=false 同步一次性注入；paced=true 用 16ms 定时器播放。
    void runPointerPath(QQuickWindow* window, const QVector<PointerStep>& steps,
                        const QString& device, bool paced);
    void stopPointerPath();
    void tickPointerPath();
    QJsonObject pointerPathJson() const;

    QTcpServer server_;
    QHash<QTcpSocket*, QByteArray> buffers_;
    QHash<QTcpSocket*, qint64> deadlines_;
    QTimer timeoutTimer_;
    QString token_;
    QString bindAddress_;
    InputRouter* router_ = nullptr;
    AppController* controller_ = nullptr;
    RemoteControl* control_ = nullptr;
    QQuickWindow* mainWindow_ = nullptr;
    QElapsedTimer rateTimer_;
    int rateCount_ = 0;

    // 最近一次指针位置（轨迹起点缺省值）
    QPointF lastPointerPos_;
    // paced 轨迹播放状态
    QTimer pathTimer_;
    QVector<PointerStep> pathSteps_;
    int pathIndex_ = 0;
    int pathDurationMs_ = 0;
    QElapsedTimer pathClock_;
    QQuickWindow* pathWindow_ = nullptr;
    QString pathDevice_;
    bool pathActive_ = false;
    bool pathPressed_ = false;
    mutable QPointingDevice* touchDevice_ = nullptr;
    /// 触摸序列状态：Begin 已发、尚未 End。
    mutable bool touchActive_ = false;
};

} // namespace cpap
