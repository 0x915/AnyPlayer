// SPDX-License-Identifier: LGPL-2.1-or-later
// 组件级输入作用域：每个 UI 组件声明自己消费哪些输入、绑定到哪些动作。
// 默认不向父级冒泡；需要冒泡必须显式 propagateUnhandled。
#pragma once

#include <QPointer>
#include <QQuickItem>
#include <QStringList>
#include <QVariantList>

namespace cpap {

class InputScope : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(QString scopeId READ scopeId WRITE setScopeId NOTIFY scopeIdChanged)
    Q_PROPERTY(bool capturesPointer READ capturesPointer WRITE setCapturesPointer
               NOTIFY capturesPointerChanged)
    Q_PROPERTY(bool capturesKeys READ capturesKeys WRITE setCapturesKeys
               NOTIFY capturesKeysChanged)
    Q_PROPERTY(bool propagateUnhandled READ propagateUnhandled WRITE setPropagateUnhandled
               NOTIFY propagateUnhandledChanged)
    Q_PROPERTY(QStringList captureTriggers READ captureTriggers WRITE setCaptureTriggers
               NOTIFY captureTriggersChanged)
    Q_PROPERTY(QVariantList bindings READ bindings WRITE setBindings NOTIFY bindingsChanged)

public:
    explicit InputScope(QQuickItem* parent = nullptr);
    ~InputScope() override;

    QString scopeId() const { return scopeId_; }
    void setScopeId(const QString& id);

    bool capturesPointer() const { return capturesPointer_; }
    void setCapturesPointer(bool value);

    bool capturesKeys() const { return capturesKeys_; }
    void setCapturesKeys(bool value);

    bool propagateUnhandled() const { return propagateUnhandled_; }
    void setPropagateUnhandled(bool value);

    /// 只捕获这些触发类型（空 = 全部）；用于容器只接管右键/滚轮等。
    QStringList captureTriggers() const { return captureTriggers_; }
    void setCaptureTriggers(const QStringList& triggers);

    /// 该作用域是否声明捕获某个触发（空列表表示全部）。
    bool capturesTrigger(const QString& trigger) const;

    QVariantList bindings() const { return bindings_; }
    void setBindings(const QVariantList& bindings);

    /// 场景坐标命中测试（可见 + enabled + 矩形内）。
    bool containsScenePoint(const QPointF& scenePos) const;

    /// 查找 trigger 对应的动作名（如 Playback.Toggle）；空表示未绑定。
    QString actionFor(const QString& trigger) const;

    /// 场景坐标下最上层的作用域（z 高者优先）。
    static InputScope* topmostAt(const QPointF& scenePos);

    /// 从焦点项向上查找所属作用域。
    static InputScope* forItem(QQuickItem* item);

    /// 当前所有作用域（供远程控制/自动化枚举）。
    static QList<InputScope*> all();

    /// 按 scopeId 查找作用域。
    static InputScope* findById(const QString& id);

signals:
    void scopeIdChanged();
    void capturesPointerChanged();
    void capturesKeysChanged();
    void propagateUnhandledChanged();
    void captureTriggersChanged();
    void bindingsChanged();

    /// 组件命中绑定后发出；参数为动作名、触发类型、场景坐标。
    void triggered(const QString& action, const QString& trigger, const QPointF& scenePos);

    void activated();

private:
    QString scopeId_;
    bool capturesPointer_ = true;
    bool capturesKeys_ = false;
    bool propagateUnhandled_ = false;
    QStringList captureTriggers_;
    QVariantList bindings_;
};

} // namespace cpap
