#include "ui/SettingsDefaultMarks.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QMetaType>
#include <QSpinBox>

#include <cmath>

namespace pet::defaultmarks {

namespace {

bool isNumeric(const QVariant &value)
{
    switch (value.userType()) {
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
    case QMetaType::Double:
    case QMetaType::Float:
        return true;
    default:
        return false;
    }
}

}  // namespace

QVariant controlValue(const QWidget *control)
{
    if (auto *check = qobject_cast<const QCheckBox *>(control))
        return check->isChecked();
    if (auto *combo = qobject_cast<const QComboBox *>(control))
        return combo->currentData();
    if (auto *spin = qobject_cast<const QSpinBox *>(control))
        return spin->value();
    if (auto *line = qobject_cast<const QLineEdit *>(control))
        return line->text();
    return QVariant();
}

bool valuesEqual(const QVariant &current, const QVariant &defaultValue)
{
    if (!current.isValid() || !defaultValue.isValid())
        return false;
    if (isNumeric(current) && isNumeric(defaultValue))
        return std::abs(current.toDouble() - defaultValue.toDouble()) < 1e-6;
    // QVariant 的 == 会把 "0.5" 和 0.5 判等；这里要求同类型再比，字符串才是严格比。
    return current.userType() == defaultValue.userType() && current == defaultValue;
}

QString defaultValueText(const QWidget *control, const QVariant &defaultValue)
{
    if (auto *check = qobject_cast<const QCheckBox *>(control))
        return defaultValue.toBool() ? QStringLiteral("开") : QStringLiteral("关");
    if (auto *combo = qobject_cast<const QComboBox *>(control)) {
        const int index = combo->findData(defaultValue);
        return index >= 0 ? combo->itemText(index) : defaultValue.toString();
    }
    if (auto *spin = qobject_cast<const QSpinBox *>(control)) {
        return spin->prefix() + defaultValue.toString() + spin->suffix();
    }
    if (auto *line = qobject_cast<const QLineEdit *>(control)) {
        const QString text = defaultValue.toString().trimmed();
        return text.isEmpty() ? QStringLiteral("（空）") : text;
    }
    return defaultValue.toString();
}

bool applyControlValue(QWidget *control, const QVariant &defaultValue)
{
    if (auto *check = qobject_cast<QCheckBox *>(control)) {
        check->setChecked(defaultValue.toBool());
        return true;
    }
    if (auto *combo = qobject_cast<QComboBox *>(control)) {
        const int index = combo->findData(defaultValue);
        if (index < 0)
            return false;
        combo->setCurrentIndex(index);
        return true;
    }
    if (auto *spin = qobject_cast<QSpinBox *>(control)) {
        spin->setValue(defaultValue.toInt());
        return true;
    }
    if (auto *line = qobject_cast<QLineEdit *>(control)) {
        line->setText(defaultValue.toString());
        return true;
    }
    return false;
}

}  // namespace pet::defaultmarks
