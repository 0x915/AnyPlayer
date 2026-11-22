// SPDX-License-Identifier: LGPL-2.1-or-later
// 组件级输入作用域测试（Qt offscreen）
#include "cpap/input/input_router.h"
#include "cpap/input/input_scope.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <QWheelEvent>

#include <cstdio>
#include <vector>

namespace {

int g_failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++g_failures;                                                        \
        }                                                                        \
    } while (0)

struct EventSpy : QObject {
    int seen = 0;
    bool eventFilter(QObject*, QEvent* event) override {
        if (event->type() == QEvent::MouseButtonPress
            || event->type() == QEvent::MouseButtonRelease
            || event->type() == QEvent::Wheel) {
            ++seen;
        }
        return false;
    }
};

struct TriggerSpy {
    std::vector<QString> actions;
};

void sendMouse(QQuickWindow& window, QEvent::Type type, const QPointF& pos,
               Qt::MouseButton button, Qt::MouseButtons buttons) {
    QMouseEvent event(type, pos, pos, button, buttons, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &event);
}

void wait(int ms) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

} // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);

    QQuickWindow window;
    window.resize(800, 600);
    window.show();

    auto* scope = new cpap::InputScope(window.contentItem());
    scope->setScopeId(QStringLiteral("video"));
    scope->setPosition(QPointF(0, 0));
    scope->setSize(QSizeF(600, 600));
    scope->setBindings(QVariantList{
        QVariantMap{{"trigger", "Primary"}, {"action", "Playback.Toggle"}},
        QVariantMap{{"trigger", "DoubleTap"}, {"action", "App.Fullscreen"}},
        QVariantMap{{"trigger", "Secondary"}, {"action", "Ui.ContextMenu"}},
        QVariantMap{{"trigger", "WheelUp"}, {"action", "Playback.VolumeUp"}},
    });

    TriggerSpy triggers;
    QObject::connect(scope, &cpap::InputScope::triggered,
                     [&triggers](const QString& action, const QString&, const QPointF&) {
        triggers.actions.push_back(action);
    });

    cpap::InputRouter router;
    EventSpy spy;
    // 先装 spy，再装 router（后装的过滤器先执行）；router 消费后 spy 看不到
    window.installEventFilter(&spy);
    router.install(&window);
    wait(50);

    // 1. 作用域内左键：被组件消费，延迟派发 Playback.Toggle
    sendMouse(window, QEvent::MouseButtonPress, QPointF(100, 100),
              Qt::LeftButton, Qt::LeftButton);
    sendMouse(window, QEvent::MouseButtonRelease, QPointF(100, 100),
              Qt::LeftButton, Qt::NoButton);
    CHECK(spy.seen == 0);
    wait(900);
    CHECK(triggers.actions.size() == 1);
    CHECK(!triggers.actions.empty() && triggers.actions[0] == "Playback.Toggle");

    // 2. 作用域外左键：不消费、不触发
    triggers.actions.clear();
    spy.seen = 0;
    sendMouse(window, QEvent::MouseButtonPress, QPointF(700, 100),
              Qt::LeftButton, Qt::LeftButton);
    sendMouse(window, QEvent::MouseButtonRelease, QPointF(700, 100),
              Qt::LeftButton, Qt::NoButton);
    CHECK(spy.seen >= 2);
    wait(900);
    CHECK(triggers.actions.empty());

    // 3. 作用域内右键：立即派发 Ui.ContextMenu 并消费
    triggers.actions.clear();
    spy.seen = 0;
    sendMouse(window, QEvent::MouseButtonPress, QPointF(200, 200),
              Qt::RightButton, Qt::RightButton);
    CHECK(spy.seen == 0);
    CHECK(triggers.actions.size() == 1);
    CHECK(!triggers.actions.empty() && triggers.actions[0] == "Ui.ContextMenu");
    sendMouse(window, QEvent::MouseButtonRelease, QPointF(200, 200),
              Qt::RightButton, Qt::NoButton);

    // 4. 作用域外右键：不触发
    triggers.actions.clear();
    sendMouse(window, QEvent::MouseButtonPress, QPointF(700, 200),
              Qt::RightButton, Qt::RightButton);
    sendMouse(window, QEvent::MouseButtonRelease, QPointF(700, 200),
              Qt::RightButton, Qt::NoButton);
    CHECK(triggers.actions.empty());

    // 5. 双击：只派发 DoubleTap，不先派发单击
    triggers.actions.clear();
    sendMouse(window, QEvent::MouseButtonPress, QPointF(300, 300),
              Qt::LeftButton, Qt::LeftButton);
    sendMouse(window, QEvent::MouseButtonRelease, QPointF(300, 300),
              Qt::LeftButton, Qt::NoButton);
    sendMouse(window, QEvent::MouseButtonPress, QPointF(300, 300),
              Qt::LeftButton, Qt::LeftButton);
    sendMouse(window, QEvent::MouseButtonRelease, QPointF(300, 300),
              Qt::LeftButton, Qt::NoButton);
    wait(900);
    CHECK(triggers.actions.size() == 1);
    CHECK(!triggers.actions.empty() && triggers.actions[0] == "App.Fullscreen");

    // 6. 滚轮：作用域内派发 WheelUp
    triggers.actions.clear();
    {
        QWheelEvent wheel(QPointF(150, 150), QPointF(150, 150), QPoint(0, 0),
                          QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&window, &wheel);
    }
    CHECK(triggers.actions.size() == 1);
    CHECK(!triggers.actions.empty() && triggers.actions[0] == "Playback.VolumeUp");

    // 7. captureTriggers：只接管右键，左键放行给 QML
    scope->setCapturesPointer(true);
    scope->setCaptureTriggers(QStringList{QStringLiteral("Secondary")});
    triggers.actions.clear();
    spy.seen = 0;
    sendMouse(window, QEvent::MouseButtonPress, QPointF(100, 100),
              Qt::LeftButton, Qt::LeftButton);
    sendMouse(window, QEvent::MouseButtonRelease, QPointF(100, 100),
              Qt::LeftButton, Qt::NoButton);
    CHECK(spy.seen >= 2);
    wait(900);
    CHECK(triggers.actions.empty());

    sendMouse(window, QEvent::MouseButtonPress, QPointF(100, 100),
              Qt::RightButton, Qt::RightButton);
    CHECK(triggers.actions.size() == 1);
    CHECK(!triggers.actions.empty() && triggers.actions[0] == "Ui.ContextMenu");
    sendMouse(window, QEvent::MouseButtonRelease, QPointF(100, 100),
              Qt::RightButton, Qt::NoButton);

    // 8. capturesPointer=false：事件放行给子控件
    scope->setCaptureTriggers(QStringList{});
    scope->setCapturesPointer(false);
    triggers.actions.clear();
    spy.seen = 0;
    sendMouse(window, QEvent::MouseButtonPress, QPointF(100, 100),
              Qt::LeftButton, Qt::LeftButton);
    sendMouse(window, QEvent::MouseButtonRelease, QPointF(100, 100),
              Qt::LeftButton, Qt::NoButton);
    CHECK(spy.seen >= 2);
    wait(900);
    CHECK(triggers.actions.empty());

    if (g_failures == 0) {
        std::printf("All input-scope tests passed.\n");
        return 0;
    }
    std::printf("%d input-scope test(s) failed.\n", g_failures);
    return 1;
}
