// SPDX-License-Identifier: LGPL-2.1-or-later
#include "http_input_server.h"
#include "app/screen_capture.h"
#include "app_controller.h"
#include "remote_control.h"
#include "remote_cursor.h"

#include "cpap/input/input_router.h"
#include "cpap/input/input_scope.h"
#include "cpap/input/remote_event.h"
#include "cpap/player/player_service.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QGuiApplication>
#include <QHostAddress>
#include <QImage>
#include <QInputMethodEvent>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QTcpSocket>
#include <QWheelEvent>

#include <QLineF>
#include <QPointingDevice>
#include <QtGui/private/qeventpoint_p.h>

#include <algorithm>

namespace cpap {

namespace {

constexpr int kMaxBody = 64 * 1024;
/// 单指远程触摸使用的点 id（多指后续扩展时按 pointerId 复用）。
constexpr int kTouchPointId = 0;
constexpr int kMaxHeader = 16 * 1024;
constexpr int kMaxRequestsPerSecond = 200;
constexpr qreal kScopeSentinel = -1.0e9;

const char* statusText(int status) {
    switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 413: return "Payload Too Large";
    case 415: return "Unsupported Media Type";
    case 429: return "Too Many Requests";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    case 501: return "Not Implemented";
    default: return "OK";
    }
}

bool constantTimeEquals(const QByteArray& a, const QByteArray& b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (int i = 0; i < a.size(); ++i)
        diff |= static_cast<unsigned char>(a.at(i) ^ b.at(i));
    return diff == 0;
}

QString headerValue(const QHash<QByteArray, QByteArray>& headers, const char* key) {
    return QString::fromLatin1(headers.value(QByteArray(key)));
}

Key parseKey(const QString& raw) {
    const QString name = raw.trimmed().toLower();
    if (name.isEmpty()) return Key::Unknown;

    static const QHash<QString, Key> table = {
        {QStringLiteral("escape"), Key::Escape},
        {QStringLiteral("esc"), Key::Escape},
        {QStringLiteral("enter"), Key::Enter},
        {QStringLiteral("return"), Key::Enter},
        {QStringLiteral("space"), Key::Space},
        {QStringLiteral("tab"), Key::Tab},
        {QStringLiteral("backspace"), Key::Backspace},
        {QStringLiteral("delete"), Key::Delete},
        {QStringLiteral("left"), Key::Left},
        {QStringLiteral("right"), Key::Right},
        {QStringLiteral("up"), Key::Up},
        {QStringLiteral("down"), Key::Down},
        {QStringLiteral("home"), Key::Home},
        {QStringLiteral("end"), Key::End},
        {QStringLiteral("pageup"), Key::PageUp},
        {QStringLiteral("pagedown"), Key::PageDown},
        {QStringLiteral("insert"), Key::Insert},
        {QStringLiteral("mediaplaypause"), Key::MediaPlayPause},
        {QStringLiteral("mediastop"), Key::MediaStop},
        {QStringLiteral("medianext"), Key::MediaNext},
        {QStringLiteral("mediaprev"), Key::MediaPrev},
        {QStringLiteral("volumeup"), Key::VolumeUp},
        {QStringLiteral("volumedown"), Key::VolumeDown},
        {QStringLiteral("volumemute"), Key::VolumeMute},
        {QStringLiteral("menu"), Key::Menu},
        {QStringLiteral("back"), Key::Back},
        {QStringLiteral("forward"), Key::Forward},
        {QStringLiteral("printscreen"), Key::PrintScreen},
        {QStringLiteral("comma"), Key::Comma},
        {QStringLiteral("period"), Key::Period},
        {QStringLiteral("slash"), Key::Slash},
        {QStringLiteral("backslash"), Key::Backslash},
        {QStringLiteral("semicolon"), Key::Semicolon},
        {QStringLiteral("quote"), Key::Quote},
        {QStringLiteral("leftbracket"), Key::LeftBracket},
        {QStringLiteral("rightbracket"), Key::RightBracket},
        {QStringLiteral("minus"), Key::Minus},
        {QStringLiteral("equal"), Key::Equal},
        {QStringLiteral("backquote"), Key::Backquote},
    };
    auto it = table.constFind(name);
    if (it != table.constEnd())
        return it.value();

    if (name.size() >= 2 && name.at(0) == QLatin1Char('f')) {
        bool ok = false;
        const int n = name.mid(1).toInt(&ok);
        if (ok && n >= 1 && n <= 12)
            return static_cast<Key>(static_cast<int>(Key::F1) + n - 1);
    }

    if (name.size() == 1) {
        const QChar c = name.at(0);
        if (c >= QLatin1Char('a') && c <= QLatin1Char('z')) {
            return static_cast<Key>(static_cast<int>(Key::A)
                                    + (c.unicode() - QLatin1Char('a').unicode()));
        }
        if (c >= QLatin1Char('0') && c <= QLatin1Char('9')) {
            return static_cast<Key>(static_cast<int>(Key::Digit0)
                                    + (c.unicode() - QLatin1Char('0').unicode()));
        }
    }

    if (name.startsWith(QStringLiteral("digit"))) {
        bool ok = false;
        const int n = name.mid(5).toInt(&ok);
        if (ok && n >= 0 && n <= 9)
            return static_cast<Key>(static_cast<int>(Key::Digit0) + n);
    }
    return Key::Unknown;
}

int toQtKey(Key key) {
    switch (key) {
    case Key::Escape: return Qt::Key_Escape;
    case Key::Enter: return Qt::Key_Return;
    case Key::Space: return Qt::Key_Space;
    case Key::Tab: return Qt::Key_Tab;
    case Key::Backspace: return Qt::Key_Backspace;
    case Key::Delete: return Qt::Key_Delete;
    case Key::Left: return Qt::Key_Left;
    case Key::Right: return Qt::Key_Right;
    case Key::Up: return Qt::Key_Up;
    case Key::Down: return Qt::Key_Down;
    case Key::Home: return Qt::Key_Home;
    case Key::End: return Qt::Key_End;
    case Key::PageUp: return Qt::Key_PageUp;
    case Key::PageDown: return Qt::Key_PageDown;
    case Key::Insert: return Qt::Key_Insert;
    case Key::MediaPlayPause: return Qt::Key_MediaPlay;
    case Key::MediaStop: return Qt::Key_MediaStop;
    case Key::MediaNext: return Qt::Key_MediaNext;
    case Key::MediaPrev: return Qt::Key_MediaPrevious;
    case Key::VolumeUp: return Qt::Key_VolumeUp;
    case Key::VolumeDown: return Qt::Key_VolumeDown;
    case Key::VolumeMute: return Qt::Key_VolumeMute;
    case Key::Menu: return Qt::Key_Menu;
    case Key::Back: return Qt::Key_Back;
    case Key::Forward: return Qt::Key_Forward;
    case Key::PrintScreen: return Qt::Key_Print;
    case Key::Comma: return Qt::Key_Comma;
    case Key::Period: return Qt::Key_Period;
    case Key::Slash: return Qt::Key_Slash;
    case Key::Backslash: return Qt::Key_Backslash;
    case Key::Semicolon: return Qt::Key_Semicolon;
    case Key::Quote: return Qt::Key_Apostrophe;
    case Key::LeftBracket: return Qt::Key_BracketLeft;
    case Key::RightBracket: return Qt::Key_BracketRight;
    case Key::Minus: return Qt::Key_Minus;
    case Key::Equal: return Qt::Key_Equal;
    case Key::Backquote: return Qt::Key_QuoteLeft;
    default: break;
    }
    const int value = static_cast<int>(key);
    if (value >= static_cast<int>(Key::F1) && value <= static_cast<int>(Key::F12))
        return Qt::Key_F1 + (value - static_cast<int>(Key::F1));
    if (value >= static_cast<int>(Key::A) && value <= static_cast<int>(Key::Z))
        return Qt::Key_A + (value - static_cast<int>(Key::A));
    if (value >= static_cast<int>(Key::Digit0) && value <= static_cast<int>(Key::Digit9))
        return Qt::Key_0 + (value - static_cast<int>(Key::Digit0));
    return 0;
}

Modifiers parseMods(const QJsonValue& value) {
    Modifiers mods = mod::None;
    QStringList tokens;
    if (value.isArray()) {
        for (const QJsonValue& entry : value.toArray())
            tokens.append(entry.toString());
    } else if (value.isString()) {
        tokens = value.toString().split(QLatin1Char('+'), Qt::SkipEmptyParts);
    }
    for (const QString& raw : tokens) {
        const QString token = raw.trimmed().toLower();
        if (token == QLatin1String("ctrl") || token == QLatin1String("control"))
            mods |= mod::Ctrl;
        else if (token == QLatin1String("alt"))
            mods |= mod::Alt;
        else if (token == QLatin1String("shift"))
            mods |= mod::Shift;
        else if (token == QLatin1String("meta") || token == QLatin1String("win")
                 || token == QLatin1String("cmd"))
            mods |= mod::Meta;
        else if (token == QLatin1String("altgr"))
            mods |= mod::AltGr;
    }
    return mods;
}

Qt::KeyboardModifiers toQtMods(Modifiers mods) {
    Qt::KeyboardModifiers out = Qt::NoModifier;
    if (mods & mod::Ctrl) out |= Qt::ControlModifier;
    if (mods & mod::Alt) out |= Qt::AltModifier;
    if (mods & mod::Shift) out |= Qt::ShiftModifier;
    if (mods & mod::Meta) out |= Qt::MetaModifier;
    if (mods & mod::AltGr) out |= Qt::GroupSwitchModifier;
    return out;
}

PointerButton parseButton(const QString& raw) {
    const QString name = raw.trimmed().toLower();
    if (name == QLatin1String("secondary") || name == QLatin1String("right"))
        return PointerButton::Secondary;
    if (name == QLatin1String("tertiary") || name == QLatin1String("middle"))
        return PointerButton::Tertiary;
    if (name == QLatin1String("back"))
        return PointerButton::Back;
    if (name == QLatin1String("forward"))
        return PointerButton::Forward;
    return PointerButton::Primary;
}

Qt::MouseButton toQtButton(PointerButton button) {
    switch (button) {
    case PointerButton::Secondary: return Qt::RightButton;
    case PointerButton::Tertiary: return Qt::MiddleButton;
    case PointerButton::Back: return Qt::BackButton;
    case PointerButton::Forward: return Qt::ForwardButton;
    default: return Qt::LeftButton;
    }
}

DeviceClass parseDevice(const QString& raw) {
    const QString name = raw.trimmed().toLower();
    if (name == QLatin1String("touch")) return DeviceClass::Touch;
    if (name == QLatin1String("pen")) return DeviceClass::Pen;
    return DeviceClass::Mouse;
}

QString deviceString(DeviceClass device) {
    switch (device) {
    case DeviceClass::Touch: return QStringLiteral("touch");
    case DeviceClass::Pen: return QStringLiteral("pen");
    default: return QStringLiteral("mouse");
    }
}

GamepadButton parseGamepadButton(const QString& raw) {
    const QString name = raw.trimmed().toLower();
    if (name == QLatin1String("east") || name == QLatin1String("b")) return GamepadButton::East;
    if (name == QLatin1String("west") || name == QLatin1String("x")) return GamepadButton::West;
    if (name == QLatin1String("north") || name == QLatin1String("y")) return GamepadButton::North;
    if (name == QLatin1String("leftbumper") || name == QLatin1String("lb")) return GamepadButton::LeftBumper;
    if (name == QLatin1String("rightbumper") || name == QLatin1String("rb")) return GamepadButton::RightBumper;
    if (name == QLatin1String("back") || name == QLatin1String("select")) return GamepadButton::Back;
    if (name == QLatin1String("start")) return GamepadButton::Start;
    if (name == QLatin1String("guide")) return GamepadButton::Guide;
    if (name == QLatin1String("dpadup")) return GamepadButton::DpadUp;
    if (name == QLatin1String("dpaddown")) return GamepadButton::DpadDown;
    if (name == QLatin1String("dpadleft")) return GamepadButton::DpadLeft;
    if (name == QLatin1String("dpadright")) return GamepadButton::DpadRight;
    return GamepadButton::South;
}

QJsonObject errorObject(const QString& code, const QString& message) {
    QJsonObject error;
    error.insert(QStringLiteral("code"), code);
    error.insert(QStringLiteral("message"), message);
    return error;
}

} // namespace

HttpInputServer::HttpInputServer(InputRouter* router, AppController* controller,
                                 RemoteControl* control, QQuickWindow* mainWindow,
                                 QObject* parent)
    : QObject(parent), router_(router), controller_(controller), control_(control),
      mainWindow_(mainWindow) {
    server_.setMaxPendingConnections(16);
    QObject::connect(&server_, &QTcpServer::newConnection,
                     this, &HttpInputServer::onNewConnection);

    timeoutTimer_.setInterval(1000);
    QObject::connect(&timeoutTimer_, &QTimer::timeout, this, [this] {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const auto sockets = deadlines_.keys();
        for (QTcpSocket* socket : sockets) {
            const qint64 deadline = deadlines_.value(socket, 0);
            if (deadline > 0 && deadline < now) {
                deadlines_.remove(socket);
                buffers_.remove(socket);
                socket->disconnectFromHost();
            }
        }
    });
    timeoutTimer_.start();

    pathTimer_.setInterval(16);
    pathTimer_.setTimerType(Qt::PreciseTimer);
    QObject::connect(&pathTimer_, &QTimer::timeout,
                     this, &HttpInputServer::tickPointerPath);
}

HttpInputServer::~HttpInputServer() {
    stop();
}

bool HttpInputServer::start(quint16 port, const QString& token,
                            const QString& bindAddress, QString* error) {
    token_ = token;
    bindAddress_ = bindAddress.isEmpty() ? QStringLiteral("127.0.0.1") : bindAddress;
    QHostAddress address;
    if (bindAddress_.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0) {
        address = QHostAddress(QHostAddress::LocalHost);
    } else if (!address.setAddress(bindAddress_)) {
        if (error) *error = QStringLiteral("无效的绑定地址：%1").arg(bindAddress_);
        return false;
    }
    if (!server_.listen(address, port)) {
        if (error) *error = server_.errorString();
        return false;
    }
    qInfo().noquote() << QStringLiteral("[cpap] remote input listening on %1:%2")
        .arg(address.toString()).arg(server_.serverPort());
    return true;
}

void HttpInputServer::stop() {
    stopPointerPath();
    timeoutTimer_.stop();
    const auto sockets = buffers_.keys();
    for (QTcpSocket* socket : sockets) {
        socket->disconnectFromHost();
        socket->deleteLater();
    }
    buffers_.clear();
    deadlines_.clear();
    server_.close();
}

void HttpInputServer::onNewConnection() {
    while (server_.hasPendingConnections()) {
        QTcpSocket* socket = server_.nextPendingConnection();
        buffers_.insert(socket, QByteArray());
        deadlines_.insert(socket, QDateTime::currentMSecsSinceEpoch() + 5000);

        QObject::connect(socket, &QTcpSocket::readyRead, this,
                         [this, socket] { onReadyRead(socket); });
        QObject::connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
            buffers_.remove(socket);
            deadlines_.remove(socket);
            socket->deleteLater();
        });
    }
}

void HttpInputServer::onReadyRead(QTcpSocket* socket) {
    QByteArray& buffer = buffers_[socket];
    buffer.append(socket->readAll());

    if (buffer.size() > kMaxHeader + kMaxBody) {
        sendError(socket, 413, QStringLiteral("payload_too_large"),
                  QStringLiteral("请求体超过 64KB"));
        return;
    }

    const int headerEnd = buffer.indexOf("\r\n\r\n");
    if (headerEnd < 0) {
        if (buffer.size() > kMaxHeader)
            sendError(socket, 431, QStringLiteral("headers_too_large"),
                      QStringLiteral("请求头超过 16KB"));
        return;
    }

    const QByteArray header = buffer.left(headerEnd);
    const QByteArray rest = buffer.mid(headerEnd + 4);

    int contentLength = 0;
    const QList<QByteArray> lines = header.split('\n');
    for (int i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines.at(i).trimmed();
        const int colon = line.indexOf(':');
        if (colon <= 0) continue;
        if (line.left(colon).trimmed().toLower() == "content-length") {
            bool ok = false;
            contentLength = line.mid(colon + 1).trimmed().toInt(&ok);
            if (!ok) contentLength = -1;
        }
    }

    if (contentLength < 0 || contentLength > kMaxBody) {
        sendError(socket, 413, QStringLiteral("payload_too_large"),
                  QStringLiteral("请求体超过 64KB"));
        return;
    }
    if (rest.size() < contentLength)
        return;

    HttpRequest request;
    const QList<QByteArray> requestLine = lines.value(0).trimmed().split(' ');
    if (requestLine.size() < 2) {
        sendError(socket, 400, QStringLiteral("bad_request"),
                  QStringLiteral("无效的请求行"));
        return;
    }
    request.method = requestLine.at(0).trimmed().toUpper();
    request.path = requestLine.at(1).trimmed();
    const int query = request.path.indexOf('?');
    if (query >= 0) {
        request.query = request.path.mid(query + 1);
        request.path = request.path.left(query);
    }

    for (int i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines.at(i).trimmed();
        if (line.isEmpty()) continue;
        const int colon = line.indexOf(':');
        if (colon <= 0) continue;
        request.headers.insert(line.left(colon).trimmed().toLower(),
                               line.mid(colon + 1).trimmed());
    }
    request.body = rest.left(contentLength);

    buffer.clear();
    deadlines_.remove(socket);
    handleRequest(socket, request);
}

void HttpInputServer::handleRequest(QTcpSocket* socket, const HttpRequest& request) {
    if (rateTimer_.elapsed() > 1000) {
        rateTimer_.restart();
        rateCount_ = 0;
    }
    if (++rateCount_ > kMaxRequestsPerSecond) {
        sendError(socket, 429, QStringLiteral("rate_limited"),
                  QStringLiteral("请求过于频繁"));
        return;
    }

    if (!hostAllowed(request) || !originAllowed(request)) {
        sendError(socket, 403, QStringLiteral("forbidden"),
                  QStringLiteral("Host/Origin 校验失败"));
        return;
    }

    const bool isHealth = request.path == "/v1/health" && request.method == "GET";
    if (!isHealth && !authorized(request)) {
        sendError(socket, 401, QStringLiteral("unauthorized"),
                  QStringLiteral("缺少或错误的 Bearer token"));
        return;
    }

    QJsonObject body;
    if (!request.body.isEmpty()) {
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(request.body, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            sendError(socket, 400, QStringLiteral("invalid_json"),
                      QStringLiteral("请求体必须是 JSON 对象"));
            return;
        }
        body = document.object();
    }

    const QString path = QString::fromLatin1(request.path);
    const QByteArray method = request.method;
    int status = 200;
    QJsonObject reply;

    if (method == "GET" && path == QLatin1String("/v1/health")) {
        reply.insert(QStringLiteral("ok"), true);
        reply.insert(QStringLiteral("remote"), true);
        reply.insert(QStringLiteral("locked"), control_ && control_->locked());
        reply.insert(QStringLiteral("pid"), static_cast<double>(QCoreApplication::applicationPid()));
    } else if (method == "GET" && path == QLatin1String("/v1/state")) {
        reply = handleState();
    } else if (method == "GET" && path == QLatin1String("/v1/windows")) {
        reply.insert(QStringLiteral("ok"), true);
        reply.insert(QStringLiteral("windows"), windowsJson());
    } else if (method == "GET" && path == QLatin1String("/v1/scopes")) {
        reply.insert(QStringLiteral("ok"), true);
        reply.insert(QStringLiteral("scopes"), scopesJson());
    } else if (method == "GET" && path == QLatin1String("/v1/catalog")) {
        reply = catalogJson();
        reply.insert(QStringLiteral("ok"), true);
    } else if (method == "GET" && path == QLatin1String("/v1/control")) {
        reply.insert(QStringLiteral("ok"), true);
        reply.insert(QStringLiteral("control"), controlJson());
    } else if (method == "POST" && path == QLatin1String("/v1/control/lock")) {
        reply = handleLock(body, &status);
    } else if (method == "POST" && path == QLatin1String("/v1/control/unlock")) {
        reply = handleUnlock(body, &status);
    } else if (method == "POST" && path == QLatin1String("/v1/control/heartbeat")) {
        reply = handleHeartbeat(body, &status);
    } else if (method == "POST" && path == QLatin1String("/v1/action")) {
        reply = handleAction(body, &status);
    } else if (method == "POST" && path == QLatin1String("/v1/scale")) {
        reply = handleScale(body, &status);
    } else if (method == "POST" && path == QLatin1String("/v1/language")) {
        reply = handleLanguage(body, &status);
    } else if (method == "POST" && path == QLatin1String("/v1/open")) {
        reply = handleOpen(body, &status);
    } else if (method == "POST" && path.startsWith(QLatin1String("/v1/actions/"))) {
        body.insert(QStringLiteral("action"), path.mid(13));
        reply = handleAction(body, &status);
    } else if (method == "POST" && path == QLatin1String("/v1/key")) {
        reply = handleKey(body, &status);
    } else if (method == "POST" && path == QLatin1String("/v1/pointer")) {
        reply = handlePointer(body, &status);
    } else if (method == "POST" && path == QLatin1String("/v1/wheel")) {
        reply = handleWheel(body, &status);
    } else if (method == "POST" && path == QLatin1String("/v1/gamepad")) {
        reply = handleGamepad(body, &status);
    } else if (method == "POST" && path == QLatin1String("/v1/gesture")) {
        reply = handleGesture(body, &status);
    } else if (method == "POST" && path == QLatin1String("/v1/batch")) {
        reply = handleBatch(body, &status);
    } else if (method == "POST" && path == QLatin1String("/v1/text")) {
        reply = handleText(body, &status);
    } else if (method == "GET" && path == QLatin1String("/v1/screenshot")) {
        QString windowName;
        for (const QByteArray& param : request.query.split('&')) {
            const int eq = param.indexOf('=');
            if (eq > 0 && param.left(eq) == "window")
                windowName = QString::fromUtf8(QByteArray::fromPercentEncoding(param.mid(eq + 1)));
        }
        QQuickWindow* target = windowName.isEmpty() ? mainWindow_ : windowForId(windowName);
        if (!target) {
            sendError(socket, 404, QStringLiteral("window_not_found"),
                      QStringLiteral("未知窗口：%1").arg(windowName));
            return;
        }
        // 只抓目标窗口的 Qt 场景，不做桌面全局截图；不会被其他窗口遮挡。
        // HDR(scRGB) 交换链是 FP16，grabWindow() 会按 8 位解释成垃圾数据，
        // 统一走 HDR 感知回读（见 app/screen_capture.*）；回读失败就直接报错，
        // 不能退回 grabWindow()，否则 HDR 下会返回一张颜色错乱的图。
        const cpap::WindowCapture capture = cpap::grabWindowHdrAware(target);
        if (!capture.ok) {
            sendError(socket, 500, QStringLiteral("capture_failed"),
                      QStringLiteral("截图失败：%1").arg(capture.error));
            return;
        }
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        capture.image.save(&buffer, "PNG");
        sendBinary(socket, 200, "image/png", png);
        return;
    } else {
        sendError(socket, 404, QStringLiteral("not_found"),
                  QStringLiteral("未知接口：%1").arg(path));
        return;
    }

    sendJson(socket, status, reply);
}

void HttpInputServer::sendJson(QTcpSocket* socket, int status, const QJsonObject& body) {
    QJsonObject root = body;
    if (!root.contains(QStringLiteral("ok")))
        root.insert(QStringLiteral("ok"), status >= 200 && status < 300);
    root.insert(QStringLiteral("status"), status);

    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Compact);
    QByteArray response;
    response += "HTTP/1.1 " + QByteArray::number(status) + " " + statusText(status) + "\r\n";
    response += "Content-Type: application/json; charset=utf-8\r\n";
    response += "Content-Length: " + QByteArray::number(payload.size()) + "\r\n";
    response += "Cache-Control: no-store\r\n";
    response += "Connection: close\r\n";
    response += "\r\n";
    response += payload;

    socket->write(response);
    socket->disconnectFromHost();
}

void HttpInputServer::sendBinary(QTcpSocket* socket, int status,
                                 const QByteArray& contentType,
                                 const QByteArray& payload) {
    QByteArray response;
    response += "HTTP/1.1 " + QByteArray::number(status) + " " + statusText(status) + "\r\n";
    response += "Content-Type: " + contentType + "\r\n";
    response += "Content-Length: " + QByteArray::number(payload.size()) + "\r\n";
    response += "Cache-Control: no-store\r\n";
    response += "Connection: close\r\n";
    response += "\r\n";
    response += payload;

    socket->write(response);
    socket->disconnectFromHost();
}

void HttpInputServer::sendError(QTcpSocket* socket, int status, const QString& code,
                                const QString& message) {
    QJsonObject root;
    root.insert(QStringLiteral("ok"), false);
    root.insert(QStringLiteral("status"), status);
    root.insert(QStringLiteral("error"), errorObject(code, message));
    sendJson(socket, status, root);
}

bool HttpInputServer::authorized(const HttpRequest& request) const {
    const QByteArray header = request.headers.value("authorization");
    static const QByteArray prefix = "Bearer ";
    if (!header.startsWith(prefix))
        return false;
    return constantTimeEquals(header.mid(prefix.size()).trimmed(), token_.toUtf8());
}

bool HttpInputServer::hostAllowed(const HttpRequest& request) const {
    const QString host = headerValue(request.headers, "host");
    if (host.isEmpty())
        return true;

    QString name = host;
    if (name.startsWith(QLatin1Char('['))) {
        const int end = name.indexOf(QLatin1Char(']'));
        if (end > 0) name = name.mid(1, end - 1);
    } else {
        const int colon = name.indexOf(QLatin1Char(':'));
        if (colon > 0) name = name.left(colon);
    }

    const bool loopback = bindAddress_ == QLatin1String("127.0.0.1")
        || bindAddress_ == QLatin1String("localhost")
        || bindAddress_ == QLatin1String("::1");
    if (!loopback)
        return true;

    return name == QLatin1String("127.0.0.1")
        || name == QLatin1String("localhost")
        || name == QLatin1String("::1");
}

bool HttpInputServer::originAllowed(const HttpRequest& request) const {
    const QString origin = headerValue(request.headers, "origin");
    if (origin.isEmpty() || origin == QLatin1String("null"))
        return true;
    // 防止任意网页通过 localhost 发起 CSRF。
    return false;
}

QJsonObject HttpInputServer::handleState() const {
    QJsonObject root;
    root.insert(QStringLiteral("ok"), true);

    QJsonObject player;
    if (auto* service = controller_ ? controller_->player() : nullptr) {
        player.insert(QStringLiteral("state"), service->state());
        player.insert(QStringLiteral("stateText"), service->stateText());
        player.insert(QStringLiteral("positionMs"), static_cast<double>(service->positionMs()));
        player.insert(QStringLiteral("durationMs"), static_cast<double>(service->durationMs()));
        player.insert(QStringLiteral("volume"), service->volume());
        player.insert(QStringLiteral("muted"), service->muted());
        player.insert(QStringLiteral("speed"), service->speed());
        player.insert(QStringLiteral("title"), service->title());
        player.insert(QStringLiteral("hasMedia"), service->hasMedia());
        player.insert(QStringLiteral("playing"), service->playing());
        player.insert(QStringLiteral("seekable"), service->seekable());
        player.insert(QStringLiteral("subtitleVisible"), service->subtitleVisible());
        player.insert(QStringLiteral("hwdecActive"), service->hwdecActive());
        player.insert(QStringLiteral("outputHdr"), service->outputHdr());
        player.insert(QStringLiteral("sourceHdr"), service->sourceHdr());
        player.insert(QStringLiteral("videoInfo"), service->videoInfo());
        player.insert(QStringLiteral("audioInfo"), service->audioInfo());
        player.insert(QStringLiteral("errorText"), service->errorText());
        player.insert(QStringLiteral("backend"), service->backendName());
    }
    root.insert(QStringLiteral("player"), player);

    QJsonObject ui;
    if (controller_) {
        ui.insert(QStringLiteral("screen"), controller_->screen());
        ui.insert(QStringLiteral("fullscreen"), controller_->fullscreen());
        ui.insert(QStringLiteral("controlsVisible"), controller_->controlsVisible());
        ui.insert(QStringLiteral("focusVisible"), controller_->focusVisible());
        ui.insert(QStringLiteral("contextMenuOpen"), controller_->contextMenuOpen());
        ui.insert(QStringLiteral("dialogOpen"), controller_->dialogOpen());
        ui.insert(QStringLiteral("sidePanelVisible"), controller_->sidePanelVisible());
        ui.insert(QStringLiteral("dockSide"), controller_->dockSide());
        ui.insert(QStringLiteral("uiScaleOverride"), controller_->uiScaleOverride());
        ui.insert(QStringLiteral("language"),
                  controller_->i18n() ? controller_->i18n()->language() : QString());
        ui.insert(QStringLiteral("uiMode"), controller_->uiMode());
        ui.insert(QStringLiteral("embeddedUi"), controller_->embeddedUi());
        ui.insert(QStringLiteral("remoteControlled"), controller_->remoteControlled());
        ui.insert(QStringLiteral("backend"), controller_->backendName());
        QJsonObject pointer;
        pointer.insert(QStringLiteral("x"), controller_->pointerPos().x());
        pointer.insert(QStringLiteral("y"), controller_->pointerPos().y());
        root.insert(QStringLiteral("pointerPos"), pointer);
    }
    root.insert(QStringLiteral("ui"), ui);

    QJsonArray contexts;
    if (router_) {
        for (ContextId id : router_->contexts().order())
            contexts.append(QString::fromLatin1(toString(id)));
    }
    root.insert(QStringLiteral("contexts"), contexts);

    QJsonObject profile;
    if (router_) {
        const DeviceProfile& p = router_->profile();
        profile.insert(QStringLiteral("hasKeyboard"), p.hasKeyboard);
        profile.insert(QStringLiteral("hasPointer"), p.hasPointer);
        profile.insert(QStringLiteral("hasTouch"), p.hasTouch);
        profile.insert(QStringLiteral("hasPen"), p.hasPen);
        profile.insert(QStringLiteral("hasGamepad"), p.hasGamepad);
        profile.insert(QStringLiteral("maxTouchPoints"), p.maxTouchPoints);
    }
    root.insert(QStringLiteral("deviceProfile"), profile);
    root.insert(QStringLiteral("window"), windowJson(mainWindow_));
    root.insert(QStringLiteral("windows"), windowsJson());
    root.insert(QStringLiteral("scopes"), scopesJson());
    root.insert(QStringLiteral("control"), controlJson());
    root.insert(QStringLiteral("pointerPath"), pointerPathJson());

    QJsonObject lastPointer;
    lastPointer.insert(QStringLiteral("x"), lastPointerPos_.x());
    lastPointer.insert(QStringLiteral("y"), lastPointerPos_.y());
    root.insert(QStringLiteral("lastPointer"), lastPointer);

    if (auto* cursor = cursorFor(mainWindow_)) {
        QJsonObject state;
        state.insert(QStringLiteral("visible"), cursor->visible());
        state.insert(QStringLiteral("x"), cursor->x());
        state.insert(QStringLiteral("y"), cursor->y());
        state.insert(QStringLiteral("device"), cursor->device());
        state.insert(QStringLiteral("pressed"), cursor->pressed());
        state.insert(QStringLiteral("longPressProgress"), cursor->longPressProgress());
        root.insert(QStringLiteral("cursor"), state);
    }
    return root;
}

void HttpInputServer::autoLockForInput(const QJsonObject& body) const {
    if (!control_ || control_->locked())
        return;
    if (!body.value(QStringLiteral("lock")).toBool(true))
        return;
    QString error;
    control_->acquire(QString::fromLatin1(RemoteControl::kAutoOwner), 0, &error);
}

QJsonObject HttpInputServer::handleOpen(const QJsonObject& body, int* status) const {
    QJsonObject reply;
    const QString path = body.value(QStringLiteral("path")).toString();
    if (path.isEmpty() || !controller_) {
        *status = 400;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("missing_path"),
                                 QStringLiteral("缺少 path 字段（或控制器未就绪）")));
        return reply;
    }

    const QUrl url = path.contains(QStringLiteral("://")) ? QUrl(path)
                                                         : QUrl::fromLocalFile(path);
    // 走和界面完全相同的入口：fileDialog.onAccepted → openUrl。
    AppController* controller = controller_;
    QMetaObject::invokeMethod(
        controller, [controller, url]() { controller->openUrl(url); }, Qt::QueuedConnection);

    reply.insert(QStringLiteral("ok"), true);
    reply.insert(QStringLiteral("url"), url.toString());
    return reply;
}

QJsonObject HttpInputServer::handleScale(const QJsonObject& body, int* status) const {
    autoLockForInput(body);
    if (!controller_) {
        *status = 503;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("no_controller"),
                                 QStringLiteral("控制器未就绪")));
        return reply;
    }
    const double scale = body.value(QStringLiteral("scale")).toDouble(0.0);
    controller_->setUiScaleOverride(scale);

    QJsonObject reply = resultJson();
    reply.insert(QStringLiteral("ok"), true);
    reply.insert(QStringLiteral("uiScaleOverride"), controller_->uiScaleOverride());
    *status = 200;
    return reply;
}

QJsonObject HttpInputServer::handleLanguage(const QJsonObject& body, int* status) const {
    if (!controller_ || !controller_->i18n()) {
        *status = 503;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("no_controller"),
                                 QStringLiteral("控制器未就绪")));
        return reply;
    }
    const QString language = body.value(QStringLiteral("language")).toString();
    if (!language.isEmpty())
        controller_->i18n()->setLanguage(language);

    QJsonObject reply = resultJson();
    reply.insert(QStringLiteral("ok"), true);
    reply.insert(QStringLiteral("language"), controller_->i18n()->language());
    reply.insert(QStringLiteral("available"),
                 QJsonArray::fromStringList(controller_->i18n()->availableLanguages()));
    *status = 200;
    return reply;
}

QJsonObject HttpInputServer::handleAction(const QJsonObject& body, int* status) const {
    autoLockForInput(body);
    const QString action = body.value(QStringLiteral("action")).toString();
    if (action.isEmpty()) {
        *status = 400;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("missing_action"),
                                 QStringLiteral("缺少 action 字段")));
        return reply;
    }

    QQuickWindow* window = mainWindow_;
    const QString windowName = body.value(QStringLiteral("window")).toString();
    if (!windowName.isEmpty()) {
        window = windowForId(windowName);
        if (!window) {
            *status = 404;
            QJsonObject reply;
            reply.insert(QStringLiteral("ok"), false);
            reply.insert(QStringLiteral("error"),
                         errorObject(QStringLiteral("window_not_found"),
                                     QStringLiteral("未知窗口：%1").arg(windowName)));
            return reply;
        }
    }

    QQuickWindow* targetWindow = window;
    bool hasTarget = false;
    QPointF point = targetPoint(body.value(QStringLiteral("target")).toObject(),
                                &targetWindow, &hasTarget);
    if (!hasTarget && targetWindow)
        point = QPointF(targetWindow->width() / 2.0, targetWindow->height() / 2.0);

    const bool handled = controller_ && controller_->triggerActionByName(action, point);
    if (auto* cursor = cursorFor(targetWindow))
        cursor->pulseAt(point.x(), point.y(), QStringLiteral("mouse"));

    *status = handled ? 200 : 404;
    QJsonObject reply;
    reply.insert(QStringLiteral("ok"), handled);
    reply.insert(QStringLiteral("handled"), handled);
    reply.insert(QStringLiteral("action"), action);
    if (!handled)
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("unknown_action"),
                                 QStringLiteral("未知动作：%1").arg(action)));
    return reply;
}

QJsonObject HttpInputServer::handleKey(const QJsonObject& body, int* status) const {
    autoLockForInput(body);
    if (router_)
        router_->clearLastAction();
    const Key key = parseKey(body.value(QStringLiteral("key")).toString());
    if (key == Key::Unknown) {
        *status = 400;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("unknown_key"),
                                 QStringLiteral("未知按键")));
        return reply;
    }

    QQuickWindow* window = mainWindow_;
    const QString windowName = body.value(QStringLiteral("window")).toString();
    if (!windowName.isEmpty()) {
        window = windowForId(windowName);
        if (!window) {
            *status = 404;
            QJsonObject reply;
            reply.insert(QStringLiteral("ok"), false);
            reply.insert(QStringLiteral("error"),
                         errorObject(QStringLiteral("window_not_found"),
                                     QStringLiteral("未知窗口：%1").arg(windowName)));
            return reply;
        }
    }

    const Modifiers mods = parseMods(body.value(QStringLiteral("mods")));
    const QString phase = body.value(QStringLiteral("phase"))
                              .toString(QStringLiteral("tap")).toLower();
    const bool repeat = body.value(QStringLiteral("repeat")).toBool(false);
    const QString text = body.value(QStringLiteral("text")).toString();
    const qint64 requestedTime = body.value(QStringLiteral("t")).toVariant().toLongLong();
    const uint64_t now = requestedTime > 0
        ? static_cast<uint64_t>(requestedTime)
        : static_cast<uint64_t>(QDateTime::currentMSecsSinceEpoch());

    const int qtKey = toQtKey(key);
    const Qt::KeyboardModifiers qtMods = toQtMods(mods);
    if (window) {
        if (phase == QLatin1String("release")) {
            sendKey(window, QEvent::KeyRelease, qtKey, qtMods, text, repeat, now);
        } else {
            sendKey(window, QEvent::KeyPress, qtKey, qtMods, text, repeat, now);
            if (phase == QLatin1String("tap"))
                sendKey(window, QEvent::KeyRelease, qtKey, qtMods, text, repeat, now + 30);
        }
    }

    *status = 200;
    QJsonObject reply = resultJson();
    reply.insert(QStringLiteral("ok"), true);
    reply.insert(QStringLiteral("key"), body.value(QStringLiteral("key")).toString());
    return reply;
}

QJsonObject HttpInputServer::handlePointer(const QJsonObject& body, int* status) {
    autoLockForInput(body);
    // 新的指针请求取消尚未播放完的 paced 轨迹，避免两股指针同时移动。
    stopPointerPath();
    if (router_)
        router_->clearLastAction();
    QQuickWindow* window = mainWindow_;
    const QString windowName = body.value(QStringLiteral("window")).toString();
    if (!windowName.isEmpty()) {
        window = windowForId(windowName);
        if (!window) {
            *status = 404;
            QJsonObject reply;
            reply.insert(QStringLiteral("ok"), false);
            reply.insert(QStringLiteral("error"),
                         errorObject(QStringLiteral("window_not_found"),
                                     QStringLiteral("未知窗口：%1").arg(windowName)));
            return reply;
        }
    }

    const QString op = body.value(QStringLiteral("op"))
                           .toString(QStringLiteral("tap")).toLower();
    const QString device = body.value(QStringLiteral("device"))
                               .toString(QStringLiteral("mouse")).toLower();
    const DeviceClass dc = parseDevice(device);
    const PointerButton button = parseButton(
        body.value(QStringLiteral("button")).toString(QStringLiteral("primary")));
    const Modifiers mods = parseMods(body.value(QStringLiteral("mods")));
    const Qt::KeyboardModifiers qtMods = toQtMods(mods);
    const qint64 requestedTime = body.value(QStringLiteral("t")).toVariant().toLongLong();
    const uint64_t now = requestedTime > 0
        ? static_cast<uint64_t>(requestedTime)
        : static_cast<uint64_t>(QDateTime::currentMSecsSinceEpoch());

    QPointF pos;
    if (body.contains(QStringLiteral("x")) && body.contains(QStringLiteral("y"))) {
        pos = QPointF(body.value(QStringLiteral("x")).toDouble(),
                      body.value(QStringLiteral("y")).toDouble());
    } else {
        QQuickWindow* targetWindow = window;
        bool hasTarget = false;
        pos = targetPoint(body.value(QStringLiteral("target")).toObject(),
                          &targetWindow, &hasTarget);
        if (!hasTarget && targetWindow)
            pos = QPointF(targetWindow->width() / 2.0, targetWindow->height() / 2.0);
        window = targetWindow;
    }

    if (!window) {
        *status = 404;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("window_not_found"),
                                 QStringLiteral("没有可用的窗口")));
        return reply;
    }

    auto parsePoint = [](const QJsonValue& value) {
        const QJsonObject object = value.toObject();
        return QPointF(object.value(QStringLiteral("x")).toDouble(),
                       object.value(QStringLiteral("y")).toDouble());
    };
    const bool paced = body.value(QStringLiteral("paced")).toBool(false);
    const int duration = std::max(1, body.value(QStringLiteral("durationMs")).toInt(300));

    if (op == QLatin1String("down") || op == QLatin1String("press")) {
        lastPointerPos_ = pos;
        updateCursor(window, pos, deviceString(dc), InputPhase::Press, now);
        sendPointerStep(window, InputPhase::Press, pos, deviceString(dc), now,
                        toQtButton(button), toQtButton(button), qtMods);
    } else if (op == QLatin1String("up") || op == QLatin1String("release")) {
        lastPointerPos_ = pos;
        updateCursor(window, pos, deviceString(dc), InputPhase::Release, now + 30);
        sendPointerStep(window, InputPhase::Release, pos, deviceString(dc), now + 30,
                        toQtButton(button), Qt::NoButton, qtMods);
    } else if (op == QLatin1String("move")) {
        lastPointerPos_ = pos;
        updateCursor(window, pos, deviceString(dc), InputPhase::Move, now);
        sendPointerStep(window, InputPhase::Move, pos, deviceString(dc), now,
                        Qt::NoButton, Qt::NoButton, qtMods);
    } else if (op == QLatin1String("cancel")) {
        // 放弃未完成的按下序列（触摸发 TouchCancel，鼠标发释放）。
        updateCursor(window, pos, deviceString(dc), InputPhase::Cancel, now);
        sendPointerStep(window, InputPhase::Cancel, pos, deviceString(dc), now,
                        toQtButton(button), Qt::NoButton, qtMods);
    } else if (op == QLatin1String("tap")) {
        lastPointerPos_ = pos;
        expandTap(window, pos, deviceString(dc), now);
    } else if (op == QLatin1String("doubletap")) {
        lastPointerPos_ = pos;
        expandDoubleTap(window, pos, deviceString(dc), now);
    } else if (op == QLatin1String("longpress")) {
        lastPointerPos_ = pos;
        expandLongPress(window, pos, deviceString(dc), now);
    } else if (op == QLatin1String("hover") || op == QLatin1String("float")
               || op == QLatin1String("glide") || op == QLatin1String("path")) {
        // 悬停轨迹：不按下，只移动。触摸没有 hover，按真实设备语义拒绝。
        if (dc == DeviceClass::Touch) {
            *status = 400;
            QJsonObject reply;
            reply.insert(QStringLiteral("ok"), false);
            reply.insert(QStringLiteral("error"),
                         errorObject(QStringLiteral("no_hover_for_touch"),
                                     QStringLiteral("触摸没有悬停轨迹，请用 drag/swipe")));
            return reply;
        }
        QPointF from = body.contains(QStringLiteral("from"))
            ? parsePoint(body.value(QStringLiteral("from")))
            : (lastPointerPos_.isNull() ? pos : lastPointerPos_);
        QPointF to = body.contains(QStringLiteral("to"))
            ? parsePoint(body.value(QStringLiteral("to"))) : pos;
        QVector<QPointF> via;
        for (const QJsonValue& entry : body.value(QStringLiteral("via")).toArray())
            via.append(parsePoint(entry));

        const auto steps = buildPath(from, via, to, duration, false, false, now);
        runPointerPath(window, steps, deviceString(dc), paced);
    } else if (op == QLatin1String("drag") || op == QLatin1String("swipe")) {
        QPointF to = pos;
        if (body.contains(QStringLiteral("to"))) {
            to = parsePoint(body.value(QStringLiteral("to")));
        } else if (body.contains(QStringLiteral("x2")) && body.contains(QStringLiteral("y2"))) {
            to = QPointF(body.value(QStringLiteral("x2")).toDouble(),
                         body.value(QStringLiteral("y2")).toDouble());
        }
        // 按下拖动：鼠标与触摸都支持；触摸没有 hover，只能走这条。
        QVector<QPointF> via;
        for (const QJsonValue& entry : body.value(QStringLiteral("via")).toArray())
            via.append(parsePoint(entry));
        if (paced) {
            QVector<PointerStep> steps = buildPath(pos, via, to, duration, true, true, now);
            for (PointerStep& step : steps) {
                step.pos += QPointF(window->position());
                step.global = true;
            }
            runPointerPath(window, steps, deviceString(dc), true);
        } else {
            expandDrag(window, pos, via, to, duration, deviceString(dc), now);
        }
    } else {
        *status = 400;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("unknown_pointer_op"),
                                 QStringLiteral("未知 pointer op：%1").arg(op)));
        return reply;
    }

    *status = 200;
    QJsonObject reply = resultJson();
    reply.insert(QStringLiteral("ok"), true);
    return reply;
}

QJsonObject HttpInputServer::handleWheel(const QJsonObject& body, int* status) const {
    autoLockForInput(body);
    if (router_)
        router_->clearLastAction();
    QQuickWindow* window = mainWindow_;
    const QString windowName = body.value(QStringLiteral("window")).toString();
    if (!windowName.isEmpty())
        window = windowForId(windowName);

    if (!window) {
        *status = 404;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("window_not_found"),
                                 QStringLiteral("没有可用的窗口")));
        return reply;
    }

    QPointF pos(body.value(QStringLiteral("x")).toDouble(window->width() / 2.0),
                body.value(QStringLiteral("y")).toDouble(window->height() / 2.0));
    const int dx = body.value(QStringLiteral("dx")).toInt(0);
    const int dy = body.value(QStringLiteral("dy")).toInt(0);
    const Modifiers mods = parseMods(body.value(QStringLiteral("mods")));
    const qint64 requestedTime = body.value(QStringLiteral("t")).toVariant().toLongLong();
    const uint64_t now = requestedTime > 0
        ? static_cast<uint64_t>(requestedTime)
        : static_cast<uint64_t>(QDateTime::currentMSecsSinceEpoch());

    sendWheel(window, pos, dx, dy, toQtMods(mods), now);
    *status = 200;
    QJsonObject reply = resultJson();
    reply.insert(QStringLiteral("ok"), true);
    return reply;
}

QJsonObject HttpInputServer::handleGamepad(const QJsonObject& body, int* status) const {
    autoLockForInput(body);
    if (router_)
        router_->clearLastAction();
    if (body.contains(QStringLiteral("axis"))) {
        *status = 501;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("not_implemented"),
                                 QStringLiteral("摇杆轴注入暂未实现，请用十字键")));
        return reply;
    }

    const GamepadButton button = parseGamepadButton(
        body.value(QStringLiteral("button")).toString(QStringLiteral("south")));
    const QString phase = body.value(QStringLiteral("phase"))
                              .toString(QStringLiteral("press")).toLower();
    const qint64 requestedTime = body.value(QStringLiteral("t")).toVariant().toLongLong();
    const uint64_t now = requestedTime > 0
        ? static_cast<uint64_t>(requestedTime)
        : static_cast<uint64_t>(QDateTime::currentMSecsSinceEpoch());

    if (router_) {
        InputEvent ev;
        ev.device = DeviceClass::Gamepad;
        ev.phase = phase == QLatin1String("release") ? InputPhase::Release : InputPhase::Press;
        ev.gamepadButton = button;
        ev.timeMs = now;
        ev.origin = InputOrigin::Remote;
        router_->submit(ev, InputOrigin::Remote);
    }

    *status = 200;
    QJsonObject reply = resultJson();
    reply.insert(QStringLiteral("ok"), true);
    return reply;
}

QJsonObject HttpInputServer::handleGesture(const QJsonObject& body, int* status) {
    autoLockForInput(body);
    stopPointerPath();
    if (router_)
        router_->clearLastAction();
    const QString type = body.value(QStringLiteral("type")).toString().toLower();
    if (type.isEmpty()) {
        *status = 400;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("missing_gesture"),
                                 QStringLiteral("缺少 type 字段")));
        return reply;
    }

    QQuickWindow* window = mainWindow_;
    const QString windowName = body.value(QStringLiteral("window")).toString();
    if (!windowName.isEmpty()) {
        window = windowForId(windowName);
        if (!window) {
            *status = 404;
            QJsonObject reply;
            reply.insert(QStringLiteral("ok"), false);
            reply.insert(QStringLiteral("error"),
                         errorObject(QStringLiteral("window_not_found"),
                                     QStringLiteral("未知窗口：%1").arg(windowName)));
            return reply;
        }
    }

    // 语义手势默认按触屏手指处理（真实 QTouchEvent）；需要鼠标轨迹时显式传 "mouse"。
    QString device = body.value(QStringLiteral("device")).toString();
    if (device.isEmpty())
        device = (type == QLatin1String("hover") || type == QLatin1String("glide"))
            ? QStringLiteral("mouse")
            : QStringLiteral("touch");

    const qint64 requestedTime = body.value(QStringLiteral("t")).toVariant().toLongLong();
    const uint64_t now = requestedTime > 0
        ? static_cast<uint64_t>(requestedTime)
        : static_cast<uint64_t>(QDateTime::currentMSecsSinceEpoch());

    if (type == QLatin1String("tap") || type == QLatin1String("doubletap")
        || type == QLatin1String("longpress")) {
        QQuickWindow* targetWindow = window;
        bool hasTarget = false;
        const QPointF point = targetPoint(body.value(QStringLiteral("target")).toObject(),
                                          &targetWindow, &hasTarget);
        if (!targetWindow) {
            *status = 404;
            QJsonObject reply;
            reply.insert(QStringLiteral("ok"), false);
            reply.insert(QStringLiteral("error"),
                         errorObject(QStringLiteral("window_not_found"),
                                     QStringLiteral("没有可用的窗口")));
            return reply;
        }
        const QPointF where = hasTarget
            ? point
            : QPointF(targetWindow->width() / 2.0, targetWindow->height() / 2.0);

        if (type == QLatin1String("tap"))
            expandTap(targetWindow, where, device, now);
        else if (type == QLatin1String("doubletap"))
            expandDoubleTap(targetWindow, where, device, now);
        else
            expandLongPress(targetWindow, where, device, now);
    } else if (type == QLatin1String("hover") || type == QLatin1String("glide")) {
        if (parseDevice(device) == DeviceClass::Touch) {
            *status = 400;
            QJsonObject reply;
            reply.insert(QStringLiteral("ok"), false);
            reply.insert(QStringLiteral("error"),
                         errorObject(QStringLiteral("no_hover_for_touch"),
                                     QStringLiteral("触摸没有悬停轨迹，请用 drag/swipe")));
            return reply;
        }
        auto parsePoint = [](const QJsonValue& value) {
            const QJsonObject object = value.toObject();
            return QPointF(object.value(QStringLiteral("x")).toDouble(),
                           object.value(QStringLiteral("y")).toDouble());
        };
        const QPointF to = body.contains(QStringLiteral("to"))
            ? parsePoint(body.value(QStringLiteral("to")))
            : QPointF(body.value(QStringLiteral("x")).toDouble(window ? window->width() / 2.0 : 0),
                      body.value(QStringLiteral("y")).toDouble(window ? window->height() / 2.0 : 0));
        const QPointF from = body.contains(QStringLiteral("from"))
            ? parsePoint(body.value(QStringLiteral("from")))
            : (lastPointerPos_.isNull() ? to : lastPointerPos_);
        QVector<QPointF> via;
        for (const QJsonValue& entry : body.value(QStringLiteral("via")).toArray())
            via.append(parsePoint(entry));
        const int duration = std::max(1, body.value(QStringLiteral("durationMs")).toInt(300));
        const bool paced = body.value(QStringLiteral("paced")).toBool(false);
        runPointerPath(window, buildPath(from, via, to, duration, false, false, now),
                       device, paced);
    } else if (type == QLatin1String("drag") || type == QLatin1String("swipe")) {
        auto parsePoint = [](const QJsonValue& value) {
            const QJsonObject object = value.toObject();
            return QPointF(object.value(QStringLiteral("x")).toDouble(),
                           object.value(QStringLiteral("y")).toDouble());
        };
        const QPointF fromPoint = parsePoint(body.value(QStringLiteral("from")));
        const QPointF toPoint = body.contains(QStringLiteral("to"))
            ? parsePoint(body.value(QStringLiteral("to")))
            : QPointF(window ? window->width() / 2.0 : 0,
                      window ? window->height() / 2.0 : 0);
        QVector<QPointF> via;
        for (const QJsonValue& entry : body.value(QStringLiteral("via")).toArray())
            via.append(parsePoint(entry));
        const int duration = std::max(1, body.value(QStringLiteral("durationMs")).toInt(300));
        const bool paced = body.value(QStringLiteral("paced")).toBool(false);
        if (paced && window) {
            QVector<PointerStep> steps =
                buildPath(fromPoint, via, toPoint, duration, true, true, now);
            for (PointerStep& step : steps) {
                step.pos += QPointF(window->position());
                step.global = true;
            }
            runPointerPath(window, steps, device, true);
        } else {
            expandDrag(window, fromPoint, via, toPoint, duration, device, now);
        }
    } else if (type == QLatin1String("wheel")) {
        const int dx = body.value(QStringLiteral("dx")).toInt(0);
        const int dy = body.value(QStringLiteral("dy")).toInt(0);
        QPointF pos(body.value(QStringLiteral("x")).toDouble(window ? window->width() / 2.0 : 0),
                    body.value(QStringLiteral("y")).toDouble(window ? window->height() / 2.0 : 0));
        sendWheel(window, pos, dx, dy, Qt::NoModifier, now);
    } else if (type == QLatin1String("pinch")) {
        *status = 501;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("not_implemented"),
                                 QStringLiteral("多指缩放需要手势层扩展，暂未实现")));
        return reply;
    } else {
        *status = 400;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("unknown_gesture"),
                                 QStringLiteral("未知手势：%1").arg(type)));
        return reply;
    }

    *status = 200;
    QJsonObject reply = resultJson();
    reply.insert(QStringLiteral("ok"), true);
    reply.insert(QStringLiteral("gesture"), type);
    return reply;
}

QJsonObject HttpInputServer::handleBatch(const QJsonObject& body, int* status) {
    autoLockForInput(body);
    stopPointerPath();
    const QString mode = body.value(QStringLiteral("mode"))
                             .toString(QStringLiteral("replay")).toLower();
    if (mode == QLatin1String("realtime")) {
        *status = 501;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("not_implemented"),
                                 QStringLiteral("realtime 批处理会阻塞 UI 线程；请用 replay（虚拟时钟）")));
        return reply;
    }

    QQuickWindow* window = mainWindow_;
    const QString windowName = body.value(QStringLiteral("window")).toString();
    if (!windowName.isEmpty())
        window = windowForId(windowName);
    if (!window) {
        *status = 404;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("window_not_found"),
                                 QStringLiteral("没有可用的窗口")));
        return reply;
    }

    if (router_)
        router_->clearLastAction();

    const QJsonArray steps = body.value(QStringLiteral("steps")).toArray();
    QJsonArray trace;
    uint64_t virtualTime = 0;
    QString lastAction;

    for (const QJsonValue& value : steps) {
        const QJsonObject step = value.toObject();
        const qint64 t = step.value(QStringLiteral("t")).toVariant().toLongLong();
        if (t > 0) {
            virtualTime = static_cast<uint64_t>(t);
            if (router_)
                router_->pump(virtualTime);
        } else {
            virtualTime += 16;
        }

        const QString dev = step.value(QStringLiteral("dev"))
                                .toString(QStringLiteral("Mouse")).toLower();
        const QString phase = step.value(QStringLiteral("phase"))
                                  .toString(QStringLiteral("Press")).toLower();

        if (dev == QLatin1String("keyboard")) {
            const Key key = parseKey(step.value(QStringLiteral("key")).toString());
            if (key != Key::Unknown) {
                const int qtKey = toQtKey(key);
                const Qt::KeyboardModifiers qtMods = toQtMods(
                    parseMods(step.value(QStringLiteral("mods"))));
                const QString text = step.value(QStringLiteral("text")).toString();
                const bool press = phase != QLatin1String("release");
                sendKey(window, press ? QEvent::KeyPress : QEvent::KeyRelease,
                        qtKey, qtMods, text, false, virtualTime, InputOrigin::Replay);
                if (press && phase == QLatin1String("tap"))
                    sendKey(window, QEvent::KeyRelease, qtKey, qtMods, text, false,
                            virtualTime + 30, InputOrigin::Replay);
            }
        } else if (dev == QLatin1String("gamepad")) {
            InputEvent ev;
            ev.device = DeviceClass::Gamepad;
            ev.phase = phase == QLatin1String("release") ? InputPhase::Release
                                                         : InputPhase::Press;
            ev.gamepadButton = parseGamepadButton(
                step.value(QStringLiteral("button")).toString(QStringLiteral("south")));
            ev.timeMs = virtualTime;
            ev.origin = InputOrigin::Replay;
            if (router_)
                router_->submit(ev, InputOrigin::Replay);
        } else {
            const DeviceClass dc = parseDevice(dev);
            const QPointF pos(step.value(QStringLiteral("x")).toDouble(),
                              step.value(QStringLiteral("y")).toDouble());
            lastPointerPos_ = pos;
            if (phase == QLatin1String("release")) {
                updateCursor(window, pos, deviceString(dc), InputPhase::Release,
                             virtualTime);
                sendPointerStep(window, InputPhase::Release, pos, deviceString(dc),
                                virtualTime, Qt::LeftButton, Qt::NoButton,
                                Qt::NoModifier, InputOrigin::Replay);
            } else if (phase == QLatin1String("move")) {
                updateCursor(window, pos, deviceString(dc), InputPhase::Move,
                             virtualTime);
                sendPointerStep(window, InputPhase::Move, pos, deviceString(dc),
                                virtualTime, Qt::NoButton, Qt::LeftButton,
                                Qt::NoModifier, InputOrigin::Replay);
            } else {
                updateCursor(window, pos, deviceString(dc), InputPhase::Press,
                             virtualTime);
                sendPointerStep(window, InputPhase::Press, pos, deviceString(dc),
                                virtualTime, Qt::LeftButton, Qt::LeftButton,
                                Qt::NoModifier, InputOrigin::Replay);
            }
        }

        const QString action = router_ ? router_->lastAction() : QString();
        if (!action.isEmpty() && action != lastAction) {
            trace.append(action);
            lastAction = action;
        }
    }

    if (router_)
        router_->flushPendingGesture();

    const QString action = router_ ? router_->lastAction() : QString();
    if (!action.isEmpty() && action != lastAction)
        trace.append(action);

    *status = 200;
    QJsonObject reply = resultJson();
    reply.insert(QStringLiteral("ok"), true);
    reply.insert(QStringLiteral("mode"), mode);
    reply.insert(QStringLiteral("trace"), trace);
    reply.insert(QStringLiteral("elapsedVirtualMs"), static_cast<double>(virtualTime));
    return reply;
}

QJsonObject HttpInputServer::handleText(const QJsonObject& body, int* status) const {
    autoLockForInput(body);
    if (router_)
        router_->clearLastAction();
    QQuickWindow* window = mainWindow_;
    const QString windowName = body.value(QStringLiteral("window")).toString();
    if (!windowName.isEmpty())
        window = windowForId(windowName);

    const QString text = body.value(QStringLiteral("text")).toString();
    if (window && !text.isEmpty())
        sendInputMethod(window, text);

    if (window && body.value(QStringLiteral("submit")).toBool(false)) {
        const qint64 requestedTime = body.value(QStringLiteral("t")).toVariant().toLongLong();
        const uint64_t now = requestedTime > 0
            ? static_cast<uint64_t>(requestedTime)
            : static_cast<uint64_t>(QDateTime::currentMSecsSinceEpoch());
        sendKey(window, QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, {}, false, now);
        sendKey(window, QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier, {}, false, now + 30);
    }

    *status = 200;
    QJsonObject reply = resultJson();
    reply.insert(QStringLiteral("ok"), true);
    return reply;
}

QJsonObject HttpInputServer::handleLock(const QJsonObject& body, int* status) const {
    if (!control_) {
        *status = 500;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("no_control"),
                                 QStringLiteral("远程控制未初始化")));
        return reply;
    }

    const QString owner = body.value(QStringLiteral("owner")).toString();
    const int leaseMs = body.value(QStringLiteral("leaseMs"))
                            .toInt(RemoteControl::kDefaultLeaseMs);
    QString error;
    if (!control_->acquire(owner, leaseMs, &error)) {
        *status = 409;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("lock_conflict"), error));
        reply.insert(QStringLiteral("control"), controlJson());
        return reply;
    }

    *status = 200;
    QJsonObject reply;
    reply.insert(QStringLiteral("ok"), true);
    reply.insert(QStringLiteral("control"), controlJson());
    return reply;
}

QJsonObject HttpInputServer::handleUnlock(const QJsonObject& body, int* status) const {
    if (!control_) {
        *status = 500;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("no_control"),
                                 QStringLiteral("远程控制未初始化")));
        return reply;
    }

    const QString owner = body.value(QStringLiteral("owner")).toString();
    QString error;
    if (!control_->release(owner, &error)) {
        *status = 409;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("unlock_denied"), error));
        reply.insert(QStringLiteral("control"), controlJson());
        return reply;
    }

    *status = 200;
    QJsonObject reply;
    reply.insert(QStringLiteral("ok"), true);
    reply.insert(QStringLiteral("control"), controlJson());
    return reply;
}

QJsonObject HttpInputServer::handleHeartbeat(const QJsonObject& body, int* status) const {
    if (!control_) {
        *status = 500;
        QJsonObject reply;
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"),
                     errorObject(QStringLiteral("no_control"),
                                 QStringLiteral("远程控制未初始化")));
        return reply;
    }

    const int leaseMs = body.value(QStringLiteral("leaseMs"))
                            .toInt(RemoteControl::kDefaultLeaseMs);
    control_->renew(leaseMs);
    *status = 200;
    QJsonObject reply;
    reply.insert(QStringLiteral("ok"), true);
    reply.insert(QStringLiteral("control"), controlJson());
    return reply;
}

QQuickWindow* HttpInputServer::windowForId(const QString& id) const {
    if (id.isEmpty() || id == QLatin1String("main"))
        return mainWindow_;

    const auto windows = QGuiApplication::topLevelWindows();
    for (QWindow* window : windows) {
        if (auto* quick = qobject_cast<QQuickWindow*>(window)) {
            if (windowId(quick) == id)
                return quick;
        }
    }
    return nullptr;
}

QString HttpInputServer::windowId(QQuickWindow* window) const {
    if (!window)
        return {};
    if (window == mainWindow_)
        return QStringLiteral("main");
    if (!window->objectName().isEmpty())
        return window->objectName();

    int index = 0;
    for (QWindow* candidate : QGuiApplication::topLevelWindows()) {
        if (auto* quick = qobject_cast<QQuickWindow*>(candidate)) {
            if (quick == window)
                return QStringLiteral("window-%1").arg(index);
            ++index;
        }
    }
    return QStringLiteral("window");
}

QJsonObject HttpInputServer::windowJson(QQuickWindow* window) const {
    QJsonObject object;
    if (!window)
        return object;
    object.insert(QStringLiteral("id"), windowId(window));
    object.insert(QStringLiteral("title"), window->title());
    object.insert(QStringLiteral("x"), window->x());
    object.insert(QStringLiteral("y"), window->y());
    object.insert(QStringLiteral("width"), window->width());
    object.insert(QStringLiteral("height"), window->height());
    object.insert(QStringLiteral("dpr"), window->devicePixelRatio());
    object.insert(QStringLiteral("visible"), window->isVisible());
    object.insert(QStringLiteral("active"), QGuiApplication::focusWindow() == window);
    object.insert(QStringLiteral("locked"), control_ && control_->locked());
    return object;
}

QJsonArray HttpInputServer::windowsJson() const {
    QJsonArray array;
    for (QWindow* window : QGuiApplication::topLevelWindows()) {
        if (auto* quick = qobject_cast<QQuickWindow*>(window))
            array.append(windowJson(quick));
    }
    return array;
}

QJsonArray HttpInputServer::scopesJson() const {
    QJsonArray array;
    for (InputScope* scope : InputScope::all()) {
        if (!scope)
            continue;
        QJsonObject object;
        object.insert(QStringLiteral("id"), scope->scopeId());
        object.insert(QStringLiteral("window"),
                      scope->window() ? windowId(scope->window()) : QString());
        const QRectF rect = scope->mapRectToScene(
            QRectF(0, 0, scope->width(), scope->height()));
        object.insert(QStringLiteral("x"), rect.x());
        object.insert(QStringLiteral("y"), rect.y());
        object.insert(QStringLiteral("width"), rect.width());
        object.insert(QStringLiteral("height"), rect.height());
        object.insert(QStringLiteral("z"), scope->z());
        object.insert(QStringLiteral("visible"), scope->isVisible());
        object.insert(QStringLiteral("enabled"), scope->isEnabled());
        array.append(object);
    }
    return array;
}

QJsonObject HttpInputServer::controlJson() const {
    QJsonObject object;
    if (!control_)
        return object;
    object.insert(QStringLiteral("locked"), control_->locked());
    object.insert(QStringLiteral("owner"), control_->owner());
    object.insert(QStringLiteral("sinceMs"), static_cast<double>(control_->lockedSinceMs()));
    object.insert(QStringLiteral("leaseMs"), control_->leaseMs());
    object.insert(QStringLiteral("forceUnlockHoldMs"), control_->forceUnlockHoldMs());
    object.insert(QStringLiteral("swallowedEvents"), static_cast<double>(control_->swallowedCount()));
    object.insert(QStringLiteral("lastBlockedType"), control_->lastBlockedType());
    return object;
}

QJsonObject HttpInputServer::catalogJson() const {
    QJsonObject object;
    if (controller_)
        object.insert(QStringLiteral("actions"),
                      QJsonArray::fromVariantList(controller_->actionCatalog()));

    QJsonArray keys;
    static const char* names[] = {
        "Escape", "Enter", "Space", "Tab", "Backspace", "Delete",
        "Left", "Right", "Up", "Down", "Home", "End", "PageUp", "PageDown",
        "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
        "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
        "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z",
        "Digit0", "Digit1", "Digit2", "Digit3", "Digit4",
        "Digit5", "Digit6", "Digit7", "Digit8", "Digit9",
        "MediaPlayPause", "MediaStop", "MediaNext", "MediaPrev",
        "VolumeUp", "VolumeDown", "VolumeMute", "Menu", "Back", "Forward"
    };
    for (const char* name : names)
        keys.append(QString::fromLatin1(name));
    object.insert(QStringLiteral("keys"), keys);

    QJsonArray gestures;
    for (const char* name : {"tap", "doubleTap", "longPress", "swipe", "drag", "wheel", "pinch"})
        gestures.append(QString::fromLatin1(name));
    object.insert(QStringLiteral("gestures"), gestures);

    QJsonArray devices;
    for (const char* name : {"mouse", "touch", "pen", "keyboard", "gamepad"})
        devices.append(QString::fromLatin1(name));
    object.insert(QStringLiteral("devices"), devices);
    return object;
}

QJsonObject HttpInputServer::resultJson() const {
    QJsonObject object;
    if (!router_)
        return object;
    if (!router_->lastAction().isEmpty())
        object.insert(QStringLiteral("action"), router_->lastAction());
    if (!router_->lastScope().isEmpty())
        object.insert(QStringLiteral("scope"), router_->lastScope());
    if (!router_->lastTrigger().isEmpty())
        object.insert(QStringLiteral("trigger"), router_->lastTrigger());
    object.insert(QStringLiteral("locked"), control_ && control_->locked());
    return object;
}

RemoteCursorModel* HttpInputServer::cursorFor(QQuickWindow* window) const {
    if (!controller_ || !window)
        return nullptr;
    return qobject_cast<RemoteCursorModel*>(controller_->remoteCursorFor(window));
}

QPointF HttpInputServer::targetPoint(const QJsonObject& target, QQuickWindow** window,
                                     bool* ok) const {
    QQuickWindow* current = *window ? *window : mainWindow_;
    if (!target.isEmpty()) {
        const QString windowName = target.value(QStringLiteral("window")).toString();
        if (!windowName.isEmpty()) {
            if (QQuickWindow* resolved = windowForId(windowName))
                current = resolved;
        }

        if (target.contains(QStringLiteral("scope"))) {
            const QPointF center = scopeCenter(
                target.value(QStringLiteral("scope")).toString(), current);
            if (center.x() > kScopeSentinel) {
                *window = current;
                *ok = true;
                return center;
            }
            *ok = false;
            return {};
        }

        if (target.contains(QStringLiteral("x")) && target.contains(QStringLiteral("y"))) {
            *window = current;
            *ok = true;
            return QPointF(target.value(QStringLiteral("x")).toDouble(),
                           target.value(QStringLiteral("y")).toDouble());
        }
    }

    const QPointF center = scopeCenter(QStringLiteral("video"), current);
    if (center.x() > kScopeSentinel) {
        *window = current;
        *ok = true;
        return center;
    }
    *window = current;
    *ok = false;
    return {};
}

QPointF HttpInputServer::scopeCenter(const QString& scopeId, QQuickWindow* window) const {
    if (!window)
        return QPointF(kScopeSentinel, kScopeSentinel);
    InputScope* scope = InputScope::findById(scopeId);
    if (!scope || scope->window() != window)
        return QPointF(kScopeSentinel, kScopeSentinel);
    return scope->mapRectToScene(
        QRectF(0, 0, scope->width(), scope->height())).center();
}

const QPointingDevice* HttpInputServer::touchDevice() const {
    if (!touchDevice_) {
        // 与真实触摸屏同类的设备：位置 + 面积能力、Finger 指针类型。
        touchDevice_ = new QPointingDevice(
            QStringLiteral("cpap-remote-touch"), 1,
            QInputDevice::DeviceType::TouchScreen,
            QPointingDevice::PointerType::Finger,
            QInputDevice::Capability::Position | QInputDevice::Capability::Area,
            10, 0);
    }
    return touchDevice_;
}

void HttpInputServer::sendPointerStep(QQuickWindow* window, InputPhase phase,
                                      const QPointF& pos, const QString& device,
                                      uint64_t timeMs, Qt::MouseButton button,
                                      Qt::MouseButtons buttons,
                                      Qt::KeyboardModifiers mods,
                                      InputOrigin origin) const {
    if (!window)
        return;

    if (device == QLatin1String("touch")) {
        if (phase == InputPhase::Press && touchActive_) {
            // 上一次触摸没收到 end：先取消，避免两段序列互相污染。
            sendPointerStep(window, InputPhase::Cancel, pos, device, timeMs,
                            button, buttons, mods, origin);
        }
        if (phase != InputPhase::Press && phase != InputPhase::Cancel && !touchActive_)
            return;

        QEvent::Type type = QEvent::TouchUpdate;
        QEventPoint::State state = QEventPoint::Updated;
        if (phase == InputPhase::Press) {
            type = QEvent::TouchBegin;
            state = QEventPoint::Pressed;
        } else if (phase == InputPhase::Release) {
            type = QEvent::TouchEnd;
            state = QEventPoint::Released;
        } else if (phase == InputPhase::Cancel) {
            type = QEvent::TouchCancel;
            state = QEventPoint::Released;
        }

        QEventPoint point(kTouchPointId, touchDevice());
        QMutableEventPoint::setState(point, state);
        QMutableEventPoint::setPosition(point, pos);
        QMutableEventPoint::setScenePosition(point, pos);
        QMutableEventPoint::setGlobalPosition(point, window->mapToGlobal(pos.toPoint()));
        QMutableEventPoint::setPressure(point, phase == InputPhase::Release ? 0.0 : 1.0);
        QMutableEventPoint::setTimestamp(point, static_cast<ulong>(timeMs));

        QTouchEvent event(type, touchDevice(), mods, {point});
        RemoteEventGuard guard(origin, device, timeMs);
        QCoreApplication::sendEvent(window, &event);

        touchActive_ = phase != InputPhase::Release && phase != InputPhase::Cancel;
        return;
    }

    QEvent::Type type = QEvent::MouseMove;
    if (phase == InputPhase::Press)
        type = QEvent::MouseButtonPress;
    else if (phase == InputPhase::Release || phase == InputPhase::Cancel) {
        type = QEvent::MouseButtonRelease;
        buttons = Qt::NoButton;
    }

    QMouseEvent event(type, pos, QPointF(window->mapToGlobal(pos.toPoint())),
                      button, buttons, mods);
    RemoteEventGuard guard(origin, device, timeMs);
    QCoreApplication::sendEvent(window, &event);
}

void HttpInputServer::sendMouse(QQuickWindow* window, QEvent::Type type,
                                const QPointF& pos, Qt::MouseButton button,
                                Qt::MouseButtons buttons, Qt::KeyboardModifiers mods,
                                const QString& device, uint64_t timeMs,
                                InputOrigin origin) const {
    if (!window)
        return;
    QMouseEvent event(type, pos, QPointF(window->mapToGlobal(pos.toPoint())),
                      button, buttons, mods);
    RemoteEventGuard guard(origin, device, timeMs);
    QCoreApplication::sendEvent(window, &event);
}

void HttpInputServer::sendKey(QQuickWindow* window, QEvent::Type type, int key,
                              Qt::KeyboardModifiers mods, const QString& text,
                              bool repeat, uint64_t timeMs, InputOrigin origin) const {
    if (!window)
        return;
    QKeyEvent event(type, key, mods, text, repeat);
    RemoteEventGuard guard(origin, QString(), timeMs);
    QCoreApplication::sendEvent(window, &event);
}

void HttpInputServer::sendWheel(QQuickWindow* window, const QPointF& pos, int dx, int dy,
                                Qt::KeyboardModifiers mods, uint64_t timeMs,
                                InputOrigin origin) const {
    if (!window)
        return;
    QWheelEvent event(pos, QPointF(window->mapToGlobal(pos.toPoint())),
                      QPoint(), QPoint(dx * 120, dy * 120),
                      Qt::NoButton, mods, Qt::ScrollUpdate, false);
    RemoteEventGuard guard(origin, QString(), timeMs);
    QCoreApplication::sendEvent(window, &event);
}

void HttpInputServer::sendInputMethod(QQuickWindow* window, const QString& text,
                                      InputOrigin origin) const {
    if (!window)
        return;
    QInputMethodEvent event;
    event.setCommitString(text);
    RemoteEventGuard guard(origin, QString(), 0);
    QCoreApplication::sendEvent(window, &event);
}

void HttpInputServer::updateCursor(QQuickWindow* window, const QPointF& pos,
                                   const QString& device, InputPhase phase,
                                   uint64_t timeMs) const {
    if (auto* cursor = cursorFor(window)) {
        InputEvent event;
        event.device = parseDevice(device);
        event.phase = phase;
        event.x = static_cast<float>(pos.x());
        event.y = static_cast<float>(pos.y());
        event.timeMs = timeMs;
        event.origin = InputOrigin::Remote;
        cursor->onInputEvent(event);
    }
}

void HttpInputServer::expandTap(QQuickWindow* window, const QPointF& pos,
                                const QString& device, uint64_t timeMs) const {
    if (!window)
        return;
    updateCursor(window, pos, device, InputPhase::Press, timeMs);
    sendPointerStep(window, InputPhase::Press, pos, device, timeMs);
    updateCursor(window, pos, device, InputPhase::Release, timeMs + 40);
    sendPointerStep(window, InputPhase::Release, pos, device, timeMs + 40,
                    Qt::LeftButton, Qt::NoButton);
    if (router_)
        router_->flushPendingGesture();
}

void HttpInputServer::expandDoubleTap(QQuickWindow* window, const QPointF& pos,
                                      const QString& device, uint64_t timeMs) const {
    if (!window)
        return;
    for (int i = 0; i < 2; ++i) {
        const uint64_t t = timeMs + static_cast<uint64_t>(i) * 90;
        updateCursor(window, pos, device, InputPhase::Press, t);
        sendPointerStep(window, InputPhase::Press, pos, device, t);
        updateCursor(window, pos, device, InputPhase::Release, t + 40);
        sendPointerStep(window, InputPhase::Release, pos, device, t + 40,
                        Qt::LeftButton, Qt::NoButton);
    }
    if (router_)
        router_->flushPendingGesture();
}

void HttpInputServer::expandLongPress(QQuickWindow* window, const QPointF& pos,
                                      const QString& device, uint64_t timeMs) {
    if (!window)
        return;
    // 长按必须真的等够时间：UI 侧（QML 定时器）按墙钟判定，
    // 一次性同步注入按下+抬起会被当成一次快速点击。
    QVector<PointerStep> steps;
    PointerStep press;
    press.atMs = timeMs;
    press.pos = pos;
    press.press = true;
    steps.append(press);
    // UI 侧长按阈值是 550ms（QML longPressMs），留出首帧延迟与余量。
    PointerStep release;
    release.atMs = timeMs + 700;
    release.pos = pos;
    release.release = true;
    steps.append(release);

    updateCursor(window, pos, device, InputPhase::Press, timeMs);
    if (router_)
        router_->pump(timeMs + 620);
    runPointerPath(window, steps, device, true);
}

void HttpInputServer::expandDrag(QQuickWindow* window, const QPointF& from,
                                 const QVector<QPointF>& via, const QPointF& to,
                                 int durationMs, const QString& device,
                                 uint64_t timeMs) {
    if (!window)
        return;
    // 指针在**屏幕**上是沿直线匀速移动的；窗口可能在中途被拖动/缩放，
    // 所以每步都要把「屏幕坐标」重新折算成「当前窗口内的场景坐标」。
    // 不这样做的话，窗口一移动，注入的固定场景坐标就会越算越偏
    // （表现为拖动被放大数倍，和真实鼠标完全不同）。
    QVector<PointerStep> steps = buildPath(from, via, to, durationMs, true, true, timeMs);
    if (steps.isEmpty())
        return;

    const QPointF origin = QPointF(window->position());
    for (PointerStep& step : steps) {
        step.pos += origin;
        step.global = true;
    }
    runPointerPath(window, steps, device, false);
}

QVector<HttpInputServer::PointerStep> HttpInputServer::buildPath(
    const QPointF& from, const QVector<QPointF>& via, const QPointF& to,
    int durationMs, bool press, bool release, uint64_t startMs) {
    QVector<QPointF> points;
    points.append(from);
    for (const QPointF& p : via)
        points.append(p);
    points.append(to);

    QVector<qreal> cumulative;
    cumulative.append(0.0);
    qreal total = 0.0;
    for (int i = 1; i < points.size(); ++i) {
        total += QLineF(points.at(i - 1), points.at(i)).length();
        cumulative.append(total);
    }

    const auto pointAt = [&](qreal distance) {
        if (total <= 0.0)
            return points.last();
        distance = std::clamp(distance, 0.0, total);
        for (int i = 1; i < points.size(); ++i) {
            if (distance <= cumulative.at(i)) {
                const qreal segment = cumulative.at(i) - cumulative.at(i - 1);
                if (segment <= 0.0)
                    return points.at(i);
                const qreal t = (distance - cumulative.at(i - 1)) / segment;
                return points.at(i - 1) + (points.at(i) - points.at(i - 1)) * t;
            }
        }
        return points.last();
    };

    durationMs = std::max(1, durationMs);
    const int count = std::clamp(durationMs / 16, 2, 120);
    QVector<PointerStep> steps;
    steps.reserve(count + 2);

    if (press) {
        PointerStep step;
        step.atMs = startMs;
        step.pos = from;
        step.press = true;
        steps.append(step);
    }
    for (int i = 1; i <= count; ++i) {
        PointerStep step;
        step.atMs = startMs
            + static_cast<uint64_t>(durationMs * (static_cast<double>(i) / count));
        step.pos = pointAt(total * i / count);
        steps.append(step);
    }
    if (release) {
        PointerStep step;
        step.atMs = startMs + static_cast<uint64_t>(durationMs);
        step.pos = to;
        step.release = true;
        steps.append(step);
    }
    return steps;
}

void HttpInputServer::runPointerPath(QQuickWindow* window,
                                     const QVector<PointerStep>& steps,
                                     const QString& device, bool paced) {
    stopPointerPath();
    if (!window || steps.isEmpty())
        return;

    if (!paced) {
        bool pressed = false;
        for (const PointerStep& step : steps) {
            const QPointF pos = step.global
                ? step.pos - QPointF(window->position()) : step.pos;
            if (step.press) {
                pressed = true;
                updateCursor(window, pos, device, InputPhase::Press, step.atMs);
                sendPointerStep(window, InputPhase::Press, pos, device, step.atMs,
                                Qt::LeftButton, Qt::LeftButton);
            } else if (step.release) {
                pressed = false;
                updateCursor(window, pos, device, InputPhase::Release, step.atMs);
                sendPointerStep(window, InputPhase::Release, pos, device, step.atMs,
                                Qt::LeftButton, Qt::NoButton);
            } else {
                updateCursor(window, pos, device, InputPhase::Move, step.atMs);
                sendPointerStep(window, InputPhase::Move, pos, device, step.atMs,
                                Qt::NoButton,
                                pressed ? Qt::LeftButton : Qt::NoButton);
            }
        }
        lastPointerPos_ = steps.last().global
            ? steps.last().pos - QPointF(window->position()) : steps.last().pos;
        return;
    }

    pathSteps_ = steps;
    pathIndex_ = 0;
    pathPressed_ = false;
    pathWindow_ = window;
    pathDevice_ = device;
    pathDurationMs_ = static_cast<int>(steps.last().atMs - steps.first().atMs);
    pathActive_ = true;
    pathClock_.start();
    pathTimer_.start(16);
}

void HttpInputServer::stopPointerPath() {
    pathTimer_.stop();
    pathActive_ = false;
    pathWindow_ = nullptr;
    pathDevice_.clear();
    pathDurationMs_ = 0;
    pathIndex_ = 0;
    pathPressed_ = false;
    pathSteps_.clear();
}

void HttpInputServer::tickPointerPath() {
    if (!pathActive_ || !pathWindow_) {
        stopPointerPath();
        return;
    }

    const qint64 elapsed = pathClock_.elapsed();
    const uint64_t start = pathSteps_.isEmpty() ? 0 : pathSteps_.first().atMs;

    while (pathIndex_ < pathSteps_.size()) {
        const PointerStep& step = pathSteps_.at(pathIndex_);
        const qint64 at = static_cast<qint64>(step.atMs) - static_cast<qint64>(start);
        if (at > elapsed)
            break;

        const QPointF pos = step.global
            ? step.pos - QPointF(pathWindow_->position()) : step.pos;
        if (step.press) {
            pathPressed_ = true;
            updateCursor(pathWindow_, pos, pathDevice_, InputPhase::Press, step.atMs);
            sendPointerStep(pathWindow_, InputPhase::Press, pos, pathDevice_, step.atMs,
                            Qt::LeftButton, Qt::LeftButton);
        } else if (step.release) {
            pathPressed_ = false;
            updateCursor(pathWindow_, pos, pathDevice_, InputPhase::Release, step.atMs);
            sendPointerStep(pathWindow_, InputPhase::Release, pos, pathDevice_, step.atMs,
                            Qt::LeftButton, Qt::NoButton);
        } else {
            updateCursor(pathWindow_, pos, pathDevice_, InputPhase::Move, step.atMs);
            sendPointerStep(pathWindow_, InputPhase::Move, pos, pathDevice_, step.atMs,
                            Qt::NoButton,
                            pathPressed_ ? Qt::LeftButton : Qt::NoButton);
        }
        lastPointerPos_ = pos;
        ++pathIndex_;
    }

    if (pathIndex_ >= pathSteps_.size())
        stopPointerPath();
}

QJsonObject HttpInputServer::pointerPathJson() const {
    QJsonObject object;
    object.insert(QStringLiteral("running"), pathActive_);
    object.insert(QStringLiteral("device"), pathDevice_);
    object.insert(QStringLiteral("durationMs"), pathDurationMs_);
    object.insert(QStringLiteral("index"), pathIndex_);
    object.insert(QStringLiteral("count"), pathSteps_.size());
    object.insert(QStringLiteral("pressed"), pathPressed_);
    const qreal progress = pathDurationMs_ > 0
        ? std::clamp(static_cast<qreal>(pathClock_.elapsed()) / pathDurationMs_, 0.0, 1.0)
        : (pathActive_ ? 0.0 : 1.0);
    object.insert(QStringLiteral("progress"), progress);
    return object;
}

} // namespace cpap
