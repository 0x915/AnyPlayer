// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/input/input_scope.h"

#include <QQuickWindow>

namespace cpap {

namespace {

QList<InputScope*>& registry() {
    static QList<InputScope*> scopes;
    return scopes;
}

} // namespace

InputScope::InputScope(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents, false);
    registry().append(this);
}

InputScope::~InputScope() {
    registry().removeAll(this);
}

void InputScope::setScopeId(const QString& id) {
    if (scopeId_ == id) return;
    scopeId_ = id;
    emit scopeIdChanged();
}

void InputScope::setCapturesPointer(bool value) {
    if (capturesPointer_ == value) return;
    capturesPointer_ = value;
    emit capturesPointerChanged();
}

void InputScope::setCapturesKeys(bool value) {
    if (capturesKeys_ == value) return;
    capturesKeys_ = value;
    emit capturesKeysChanged();
}

void InputScope::setPropagateUnhandled(bool value) {
    if (propagateUnhandled_ == value) return;
    propagateUnhandled_ = value;
    emit propagateUnhandledChanged();
}

void InputScope::setCaptureTriggers(const QStringList& triggers) {
    if (captureTriggers_ == triggers) return;
    captureTriggers_ = triggers;
    emit captureTriggersChanged();
}

bool InputScope::capturesTrigger(const QString& trigger) const {
    if (captureTriggers_.isEmpty()) return true;
    for (const QString& entry : captureTriggers_) {
        if (entry.compare(trigger, Qt::CaseInsensitive) == 0) return true;
    }
    return false;
}

void InputScope::setBindings(const QVariantList& bindings) {
    if (bindings_ == bindings) return;
    bindings_ = bindings;
    emit bindingsChanged();
}

bool InputScope::containsScenePoint(const QPointF& scenePos) const {
    if (!isVisible() || !isEnabled()) return false;
    const QRectF rect = mapRectToScene(QRectF(0, 0, width(), height()));
    return rect.contains(scenePos);
}

QString InputScope::actionFor(const QString& trigger) const {
    for (const QVariant& entry : bindings_) {
        const QVariantMap map = entry.toMap();
        const QString name = map.value(QStringLiteral("trigger")).toString();
        if (name.compare(trigger, Qt::CaseInsensitive) == 0) {
            return map.value(QStringLiteral("action")).toString();
        }
    }
    return {};
}

InputScope* InputScope::topmostAt(const QPointF& scenePos) {
    InputScope* best = nullptr;
    qreal bestZ = -1.0e9;

    for (InputScope* scope : registry()) {
        if (!scope || !scope->containsScenePoint(scenePos)) continue;
        const qreal z = scope->z();
        if (!best || z >= bestZ) {
            best = scope;
            bestZ = z;
        }
    }
    return best;
}

InputScope* InputScope::forItem(QQuickItem* item) {
    for (QQuickItem* current = item; current; current = current->parentItem()) {
        if (auto* scope = qobject_cast<InputScope*>(current))
            return scope;
    }
    return nullptr;
}

QList<InputScope*> InputScope::all() {
    return registry();
}

InputScope* InputScope::findById(const QString& id) {
    for (InputScope* scope : registry()) {
        if (scope && scope->scopeId() == id)
            return scope;
    }
    return nullptr;
}

} // namespace cpap
