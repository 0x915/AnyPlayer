// SPDX-License-Identifier: LGPL-2.1-or-later
// UI 数值属性模板：
//   · 值以「100% 缩放（= 物理像素）」存盘，GET 时乘除换算后返回，SET 时反算回 1x 存盘；
//   · 缩放系数是共享的浮点数智能指针，属性本身不存缩放值；
//   · 写入即落盘（见 PersistenceManager）；
//   · 不能缩放/无需缩放的数值：构造时传空缩放指针即可固定为「原样」行为。
#pragma once

#include "persistence_manager.h"

#include <QObject>
#include <QPointF>
#include <QSizeF>
#include <QString>
#include <QVariant>
#include <QVector2D>
#include <QVector3D>

#include <functional>
#include <memory>
#include <utility>

namespace cpap::ui {

// ---------------------------------------------------------------------------
// 共享缩放系数
// ---------------------------------------------------------------------------

/// 多个 UI 数值属性共享同一个缩放系数实例；属性持有 shared_ptr，
/// 因此不会访问到已释放的缩放数（语义上也不可能，但显式约束更安全）。
class ScaleFactor : public QObject {
    Q_OBJECT

public:
    explicit ScaleFactor(qreal value = 1.0, QObject* parent = nullptr)
        : QObject(parent), value_(value > 0.0 ? value : 1.0) {}

    qreal value() const { return value_; }

    void setValue(qreal value) {
        const qreal v = value > 0.0 ? value : 1.0;
        if (qFuzzyCompare(1.0 + value_, 1.0 + v))
            return;
        value_ = v;
        emit changed();
    }

signals:
    void changed();

private:
    qreal value_ = 1.0;
};

using ScaleFactorPtr = std::shared_ptr<ScaleFactor>;

// ---------------------------------------------------------------------------
// 正/逆缩放算法
// ---------------------------------------------------------------------------

/// 默认：线性缩放。int / qreal / QPointF / QSizeF / QVector2D / QVector3D 这类
/// 本来就是 N 维数值，直接乘除即可（不需要逐分量拆包）。
template <typename T>
struct ScaleCodec {
    static T fromStored(const T& stored, qreal scale) { return stored / scale; }
    static T toStored(const T& value, qreal scale) { return value * scale; }
};

/// 布尔值不是数值：无论有没有缩放系数都原样通过
template <>
struct ScaleCodec<bool> {
    static bool fromStored(const bool& stored, qreal) { return stored; }
    static bool toStored(const bool& value, qreal) { return value; }
};

/// 文本同理
template <>
struct ScaleCodec<QString> {
    static QString fromStored(const QString& stored, qreal) { return stored; }
    static QString toStored(const QString& value, qreal) { return value; }
};

/// 「相对比例」数据模式（0..1、0.5~1.5 倍这类）：不能随屏幕缩放放大，算法独立。
struct RelativeFraction {
    qreal value = 1.0;

    RelativeFraction() = default;
    explicit RelativeFraction(qreal v) : value(v) {}
    operator qreal() const { return value; }
};

template <>
struct ScaleCodec<RelativeFraction> {
    static RelativeFraction fromStored(const RelativeFraction& stored, qreal) { return stored; }
    static RelativeFraction toStored(const RelativeFraction& value, qreal) { return value; }
};

// ---------------------------------------------------------------------------
// 数值属性（纯 C++ 内核）
// ---------------------------------------------------------------------------

/// QVariant → T：QSettings 从 INI 读回来的布尔是字符串 "true"/"false"，
/// 直接 toBool() 会把 "false" 当成真值，这里显式处理。
template <typename T>
inline T variantTo(const QVariant& value) {
    return value.value<T>();
}

template <>
inline bool variantTo<bool>(const QVariant& value) {
    if (value.metaType().id() == QMetaType::QString) {
        const QString text = value.toString().trimmed().toLower();
        return text == QLatin1String("true") || text == QLatin1String("1")
               || text == QLatin1String("yes");
    }
    return value.toBool();
}

/// T 为值类型，Codec 决定正逆处理算法（特殊数据模式给独立 Codec）。
/// scale 为空 → 关闭缩放：读原值、写原值。
template <typename T, typename Codec = ScaleCodec<T>>
class UiProperty {
public:
    UiProperty(PersistenceManager& storage, QString key, T fallback, ScaleFactorPtr scale)
        : storage_(storage), key_(std::move(key)), fallback_(std::move(fallback)),
          scale_(std::move(scale)) {}

    /// 读取：结合当前缩放换算后返回
    T value() const {
        const QVariant stored = storage_.raw(key_);
        if (!stored.isValid())
            return fallback_;
        return Codec::fromStored(variantTo<T>(stored), scaleValue());
    }

    /// 写入：反算回 1x 缩放后立即落盘
    void setValue(const T& value) {
        storage_.storeRaw(key_, QVariant::fromValue(Codec::toStored(value, scaleValue())));
        notify();
    }

    void setFallback(const T& fallback) { fallback_ = fallback; }
    QString key() const { return key_; }
    bool scaled() const { return static_cast<bool>(scale_); }
    bool isPresent() const { return storage_.contains(key_); }

    /// 值变化回调（QML 包装层用来发 valueChanged）
    void setObserver(std::function<void()> observer) { observer_ = std::move(observer); }
    void notify() const {
        if (observer_)
            observer_();
    }

private:
    qreal scaleValue() const { return scale_ ? scale_->value() : 1.0; }

    PersistenceManager& storage_;
    QString key_;
    T fallback_;
    ScaleFactorPtr scale_;
    std::function<void()> observer_;
};

/// 便捷别名：底层本来就是 N 维数值，直接乘除即可
using IntScale = UiProperty<int>;
using FloatScale = UiProperty<qreal>;
using Vec2Scale = UiProperty<QPointF>;
using SizeScale = UiProperty<QSizeF>;
using Vec3Scale = UiProperty<QVector3D>;
using RatioScale = UiProperty<RelativeFraction>;

// ---------------------------------------------------------------------------
// QML 可见包装（Q_PROPERTY 不能写在模板里，信号放到非模板基类）
// ---------------------------------------------------------------------------

class UiValueBase : public QObject {
    Q_OBJECT
    /// 已结合缩放换算后的值
    Q_PROPERTY(QVariant value READ valueVariant WRITE setValueVariant NOTIFY valueChanged)
    /// 配置文件里是否已有该值（用于「没有就按屏幕算一个默认值」这类回退）
    Q_PROPERTY(bool present READ present NOTIFY presentChanged)

public:
    using QObject::QObject;

    QVariant valueVariant() const { return readVariant(); }
    void setValueVariant(const QVariant& value) { writeVariant(value); }
    bool present() const { return presentImpl(); }

signals:
    void valueChanged();
    void presentChanged();

protected:
    virtual QVariant readVariant() const = 0;
    virtual void writeVariant(const QVariant& value) = 0;
    virtual bool presentImpl() const = 0;
};

template <typename T, typename Codec = ScaleCodec<T>>
class UiValue : public UiValueBase {
public:
    UiValue(PersistenceManager& storage, const QString& key, T fallback, ScaleFactorPtr scale)
        : UiValueBase(storage.ownerObject()), property_(storage, key, fallback, scale) {
        if (scale) {
            // 缩放变化 → 逻辑值变化 → 通知 QML 重读
            connect(scale.get(), &ScaleFactor::changed, this, &UiValueBase::valueChanged);
        }
        property_.setObserver([this] {
            emit valueChanged();
            emit presentChanged();
        });
    }

    T typed() const { return property_.value(); }
    void setTyped(const T& value) { property_.setValue(value); }

protected:
    QVariant readVariant() const override { return QVariant::fromValue(property_.value()); }
    void writeVariant(const QVariant& value) override {
        property_.setValue(variantTo<T>(value));
    }
    bool presentImpl() const override { return property_.isPresent(); }

private:
    UiProperty<T, Codec> property_;
};

} // namespace cpap::ui
