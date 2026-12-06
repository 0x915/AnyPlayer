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

class QTcpSocket;
class QQuickWindow;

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
    QJsonObject handlePointer(const QJsonObject& body, int* status) const;
    QJsonObject handleWheel(const QJsonObject& body, int* status) const;
    QJsonObject handleGamepad(const QJsonObject& body, int* status) const;
    QJsonObject handleGesture(const QJsonObject& body, int* status) const;
    QJsonObject handleBatch(const QJsonObject& body, int* status) const;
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
                         const QString& device, uint64_t timeMs) const;
    void expandDrag(QQuickWindow* window, const QPointF& from, const QPointF& to,
                    int durationMs, const QString& device, uint64_t timeMs) const;
    void updateCursor(QQuickWindow* window, const QPointF& pos,
                      const QString& device, InputPhase phase,
                      uint64_t timeMs) const;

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
};

} // namespace cpap
