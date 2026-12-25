#pragma once

#include <QString>

class QLabel;
class QWidget;

namespace pet::settingsguide {

/// 设置页分区标题 → 一句「这里是什么」的说明（M4-T88，移植旧版
/// `pet/settings_page_guide.py` 的 SECTION_GUIDE：说这里是什么、改了会怎样，一句话，
/// 不出现黑话）。先查静态表，再查动态标题前缀（「供应商 N · XX」这类）；都没有返回
/// 空串（这一块就不挂说明）。
QString description(const QString &sectionTitle);

/// 给分区标题配的说明行（objectName `settingSectionDesc`，自动换行，12px 灰字）；
/// 标题没有登记说明时返回 nullptr，调用方不必再判空文案。
QLabel *makeDescriptionLabel(const QString &sectionTitle, QWidget *parent);

}  // namespace pet::settingsguide
