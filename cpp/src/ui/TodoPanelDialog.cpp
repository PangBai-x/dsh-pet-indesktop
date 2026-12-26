#include "ui/TodoPanelDialog.h"

#include <QDialogButtonBox>
#include <QDateEdit>
#include <QFormLayout>
#include <QLineEdit>
#include <QComboBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QTimeEdit>
#include <QVBoxLayout>

namespace pet {

namespace {

QString itemLabel(const todo::TodoItem &item) {
    const QString mark = item.enabled ? QStringLiteral("☑") : QStringLiteral("☐");
    const QString kind = item.kind == QLatin1String("daily")
                             ? QStringLiteral("每天")
                             : item.date;
    return QStringLiteral("%1 %2（%3 %4）").arg(mark, item.title, kind, item.time);
}

/// 单条编辑对话框：返回编辑后的条目；用户取消返回原条目且 *ok=false。
todo::TodoItem editItemDialog(const todo::TodoItem &initial, bool *ok, QWidget *parent) {
    QDialog dialog(parent);
    dialog.setWindowTitle(QStringLiteral("编辑待办"));
    auto *form = new QFormLayout(&dialog);
    auto *title = new QLineEdit(initial.title, &dialog);
    title->setMaxLength(todo::kTodoTitleLimit);
    form->addRow(QStringLiteral("标题"), title);
    auto *kind = new QComboBox(&dialog);
    kind->addItem(QStringLiteral("单次"), QStringLiteral("once"));
    kind->addItem(QStringLiteral("每天"), QStringLiteral("daily"));
    kind->setCurrentIndex(initial.kind == QLatin1String("daily") ? 1 : 0);
    form->addRow(QStringLiteral("类型"), kind);
    auto *timeEdit = new QTimeEdit(&dialog);
    timeEdit->setDisplayFormat(QStringLiteral("HH:mm"));
    timeEdit->setTime(QTime::fromString(initial.time, QStringLiteral("HH:mm")));
    form->addRow(QStringLiteral("时间"), timeEdit);
    auto *dateEdit = new QDateEdit(&dialog);
    dateEdit->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
    dateEdit->setCalendarPopup(true);
    dateEdit->setDate(QDate::fromString(initial.date, QStringLiteral("yyyy-MM-dd")));
    form->addRow(QStringLiteral("日期（单次）"), dateEdit);
    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    // 类型切换：daily 时禁用日期
    QObject::connect(kind, &QComboBox::currentIndexChanged, dateEdit, [kind, dateEdit]() {
        dateEdit->setEnabled(kind->currentData().toString() == QLatin1String("once"));
    });
    dateEdit->setEnabled(initial.kind == QLatin1String("once"));
    if (dialog.exec() != QDialog::Accepted || ok == nullptr) {
        if (ok != nullptr)
            *ok = false;
        return initial;
    }
    *ok = true;
    todo::TodoItem item = initial;
    item.title = title->text().trimmed();
    item.kind = kind->currentData().toString();
    item.time = timeEdit->time().toString(QStringLiteral("HH:mm"));
    item.date = item.kind == QLatin1String("once")
                    ? dateEdit->date().toString(QStringLiteral("yyyy-MM-dd"))
                    : QString();
    return item;
}

}  // namespace

TodoPanelDialog::TodoPanelDialog(const QList<todo::TodoItem> &items, QWidget *parent,
                                 bool reminderEnabled)
    : QDialog(parent), m_items(items), m_reminderEnabled(reminderEnabled) {
    setWindowTitle(QStringLiteral("待办提醒"));
    resize(420, 420);
    auto *layout = new QVBoxLayout(this);
    m_list = new QListWidget(this);
    layout->addWidget(m_list, 1);
    m_nextLabel = new QLabel(this);
    m_nextLabel->setObjectName(QStringLiteral("todoNextLabel"));
    layout->addWidget(m_nextLabel);
    auto *buttons = new QHBoxLayout;
    m_add = new QPushButton(QStringLiteral("新建"), this);
    m_edit = new QPushButton(QStringLiteral("编辑"), this);
    m_remove = new QPushButton(QStringLiteral("删除"), this);
    m_toggle = new QPushButton(QStringLiteral("启用/停用"), this);
    buttons->addWidget(m_add);
    buttons->addWidget(m_edit);
    buttons->addWidget(m_remove);
    buttons->addWidget(m_toggle);
    buttons->addStretch(1);
    layout->addLayout(buttons);
    // 4.4.195：确定/取消（此前只有 Close 按钮 → exec() 永远是 Rejected，整表保存丢失）。
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(box);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_add, &QPushButton::clicked, this, &TodoPanelDialog::addItem);
    connect(m_edit, &QPushButton::clicked, this, &TodoPanelDialog::editItem);
    connect(m_remove, &QPushButton::clicked, this, &TodoPanelDialog::removeItem);
    connect(m_toggle, &QPushButton::clicked, this, &TodoPanelDialog::toggleEnabled);
    reloadList();
}

int TodoPanelDialog::currentRow() const {
    const int row = m_list->currentRow();
    return (row >= 0 && row < m_items.size()) ? row : -1;
}

void TodoPanelDialog::reloadList() {
    m_list->clear();
    for (const todo::TodoItem &item : m_items)
        m_list->addItem(itemLabel(item));
    // 下一条摘要（旧版 todo/panel.py::_refresh_next_label 口径）。
    if (m_nextLabel != nullptr) {
        if (!m_reminderEnabled) {
            m_nextLabel->setText(
                QStringLiteral("提醒已关闭：可在 桌宠设置 → 功能 → 待办提醒 中开启"));
        } else {
            const QString summary = todo::summarizeNext(m_items, QDateTime::currentDateTime());
            m_nextLabel->setText(summary.isEmpty() ? QString()
                                                   : QStringLiteral("下一条：%1").arg(summary));
        }
    }
    m_dirty = true;
}

void TodoPanelDialog::addItem() {
    bool ok = false;
    const todo::TodoItem item =
        editItemDialog(todo::newTodoItem(QString(), QStringLiteral("once"),
                                         todo::kDefaultTodoTime),
                       &ok, this);
    if (!ok || item.title.isEmpty())
        return;
    if (m_items.size() >= todo::kTodoItemsLimit)
        return;
    m_items.append(item);
    reloadList();
}

void TodoPanelDialog::editItem() {
    const int row = currentRow();
    if (row < 0)
        return;
    bool ok = false;
    const todo::TodoItem item = editItemDialog(m_items.at(row), &ok, this);
    if (!ok || item.title.isEmpty())
        return;
    todo::TodoItem edited = item;
    // 内容/时间变更后重新武装，避免沿用旧触发戳漏提醒（旧版 save_editor 口径）。
    edited.firedLeadSlot.clear();
    edited.firedDueSlot.clear();
    m_items[row] = edited;
    reloadList();
}

void TodoPanelDialog::removeItem() {
    const int row = currentRow();
    if (row < 0)
        return;
    m_items.removeAt(row);
    reloadList();
}

void TodoPanelDialog::toggleEnabled() {
    const int row = currentRow();
    if (row < 0)
        return;
    m_items[row].enabled = !m_items[row].enabled;
    reloadList();
}

}  // namespace pet
