#pragma once

/// 设置页「已修改」标记 / 默认值小字 / 单项「改回默认」的控件侧纯函数
/// （M4-T87，移植旧版 `settings_default_marks.py` 的四个适配器）。
///
/// 只认四类控件：开关（QCheckBox）/ 下拉（QComboBox）/ 整数框（QSpinBox）/
/// 单行文本（QLineEdit）。其余控件（浮点框、多行文本、复合控件等）整行不参与，
/// 既不显示标记也不报错——与旧版一致。
#include <QString>
#include <QVariant>

class QWidget;

namespace pet::defaultmarks {

/// 受支持的控件当前值：开关 = bool、下拉 = currentData、整数框 = value、文本 = text。
/// 不支持的控件返回无效 QVariant。
QVariant controlValue(const QWidget *control);

/// 当前值与默认值是否一致：数字跨 int / double 容忍（1e-6），字符串严格比。
/// 任一侧无效返回 false。
bool valuesEqual(const QVariant &current, const QVariant &defaultValue);

/// 默认值的用户可读写法：开关 = 开 / 关，下拉 = 选项文案，整数框 = 前缀 + 值 + 后缀，
/// 文本 = 内容（空的写「（空）」）。
QString defaultValueText(const QWidget *control, const QVariant &defaultValue);

/// 把默认值写回控件（与用户手改走同一套控件接口；落盘时机跟这一行自己的保存语义）。
/// 下拉里没有这一项时写不进去，返回 false。
bool applyControlValue(QWidget *control, const QVariant &defaultValue);

}  // namespace pet::defaultmarks
