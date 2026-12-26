#include "ui/TodoPanelDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDateTime>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QScrollArea>
#include <QTimeEdit>
#include <QVBoxLayout>

namespace pet {

namespace {

QString panelStyleSheet(QWidget *widget) {
    const bool dark = widget->palette().color(QPalette::Window).lightness() < 128;
    const QString window = dark ? QStringLiteral("#202024") : QStringLiteral("#fcfcfd");
    const QString card = dark ? QStringLiteral("#2a2a30") : QStringLiteral("#ffffff");
    const QString border = dark ? QStringLiteral("#3a3a42") : QStringLiteral("#e2e4e8");
    const QString divider = dark ? QStringLiteral("#33333a") : QStringLiteral("#eceef1");
    const QString text = dark ? QStringLiteral("#e0e0e6") : QStringLiteral("#252525");
    const QString hint = dark ? QStringLiteral("#9a9aa3") : QStringLiteral("#777777");
    const QString hover = dark ? QStringLiteral("#303036") : QStringLiteral("#f4f5f6");
    const QString accent = QStringLiteral("#0a84ff");
    return QStringLiteral(
               "QDialog, QWidget#todoRowsHost { background: %1; color: %5; font-size: 13px; }"
               "QLabel#pageTitle { font-size: 22px; font-weight: 600; color: %5; }"
               "QLabel#todoNextLabel, QLabel#todoHintLabel, QLabel#todoEmptyLabel {"
               "  color: %6; font-size: 12px; }"
               "QFrame#todoEditorCard, QFrame#todoListCard { background: %2; border: 1px solid %3;"
               "  border-radius: 12px; }"
               "QFrame#todoDivider { background: %4; border: none; }"
               "QLineEdit, QComboBox, QTimeEdit, QDateEdit { background: %1; color: %5;"
               "  border: 1px solid %3; border-radius: 7px; min-height: 30px; padding: 0 8px; }"
               "QPushButton { background: %2; color: %5; border: 1px solid %3; border-radius: 7px;"
               "  min-height: 26px; padding: 3px 14px; }"
               "QPushButton:hover { background: %7; }"
               "QPushButton:disabled { color: %6; border-color: %4; }"
               "QPushButton[accent=\"true\"] { background: %8; color: #ffffff; border: 1px solid %8; }"
               "QPushButton[accent=\"true\"]:disabled { background: %4; color: %6;"
               "  border-color: %4; }"
               "QScrollArea { border: none; background: transparent; }")
        .arg(window, card, border, divider, text, hint, hover, accent);
}

QFrame *makeDivider(QWidget *parent) {
    auto *line = new QFrame(parent);
    line->setObjectName(QStringLiteral("todoDivider"));
    line->setFixedHeight(1);
    line->setFrameShape(QFrame::NoFrame);
    return line;
}

}  // namespace

QString TodoPanelDialog::badgeText(const todo::TodoItem &item, const QDate &today) {
    if (item.kind == QLatin1String("daily"))
        return QStringLiteral("每天 %1").arg(item.time);
    if (item.date < today.toString(QStringLiteral("yyyy-MM-dd")))
        return QStringLiteral("已过期");
    const QDate day = QDate::fromString(item.date, QStringLiteral("yyyy-MM-dd"));
    if (!day.isValid())
        return item.time;
    return QStringLiteral("%1月%2日 %3").arg(day.month()).arg(day.day()).arg(item.time);
}

TodoPanelDialog::TodoPanelDialog(const QList<todo::TodoItem> &items, QWidget *parent,
                                 bool reminderEnabled)
    : QDialog(parent), m_items(items), m_reminderEnabled(reminderEnabled) {
    setWindowTitle(QStringLiteral("待办提醒"));
    setObjectName(QStringLiteral("todoPanelDialog"));
    setModal(false);
    resize(500, 520);
    setMinimumSize(440, 380);
    setStyleSheet(panelStyleSheet(this));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 14);
    root->setSpacing(10);

    auto *header = new QVBoxLayout;
    header->setSpacing(2);
    auto *title = new QLabel(QStringLiteral("待办提醒"), this);
    title->setObjectName(QStringLiteral("pageTitle"));
    header->addWidget(title);
    m_nextLabel = new QLabel(this);
    m_nextLabel->setObjectName(QStringLiteral("todoNextLabel"));
    m_nextLabel->setWordWrap(true);
    header->addWidget(m_nextLabel);
    root->addLayout(header);

    m_editorCard = new QFrame(this);
    m_editorCard->setObjectName(QStringLiteral("todoEditorCard"));
    auto *form = new QGridLayout(m_editorCard);
    form->setContentsMargins(12, 10, 12, 12);
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(8);
    m_titleEdit = new QLineEdit(m_editorCard);
    m_titleEdit->setObjectName(QStringLiteral("todoTitleEdit"));
    m_titleEdit->setPlaceholderText(QStringLiteral("待办内容（必填）"));
    m_titleEdit->setMaxLength(todo::kTodoTitleLimit);
    form->addWidget(new QLabel(QStringLiteral("内容"), m_editorCard), 0, 0);
    form->addWidget(m_titleEdit, 0, 1, 1, 4);
    m_kindCombo = new QComboBox(m_editorCard);
    m_kindCombo->setObjectName(QStringLiteral("todoKindSelect"));
    m_kindCombo->addItem(QStringLiteral("单次"), QStringLiteral("once"));
    m_kindCombo->addItem(QStringLiteral("每天"), QStringLiteral("daily"));
    m_timeEdit = new QTimeEdit(m_editorCard);
    m_timeEdit->setObjectName(QStringLiteral("todoTimeEdit"));
    m_timeEdit->setDisplayFormat(QStringLiteral("HH:mm"));
    m_timeEdit->setTime(QTime(9, 0));
    m_dateEdit = new QDateEdit(m_editorCard);
    m_dateEdit->setObjectName(QStringLiteral("todoDateEdit"));
    m_dateEdit->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
    m_dateEdit->setCalendarPopup(true);
    m_dateEdit->setDate(QDate::currentDate());
    form->addWidget(new QLabel(QStringLiteral("重复"), m_editorCard), 1, 0);
    form->addWidget(m_kindCombo, 1, 1);
    form->addWidget(m_timeEdit, 1, 2);
    form->addWidget(m_dateEdit, 1, 3);
    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    actions->addStretch(1);
    m_cancelBtn = new QPushButton(QStringLiteral("取消"), m_editorCard);
    m_saveBtn = new QPushButton(QStringLiteral("保存"), m_editorCard);
    m_saveBtn->setObjectName(QStringLiteral("todoSaveButton"));
    m_saveBtn->setProperty("accent", true);
    m_saveBtn->setDefault(true);
    actions->addWidget(m_cancelBtn);
    actions->addWidget(m_saveBtn);
    form->addLayout(actions, 2, 0, 1, 4);
    form->setColumnStretch(1, 1);
    form->setColumnStretch(2, 1);
    form->setColumnStretch(3, 1);
    m_editorCard->setVisible(false);
    root->addWidget(m_editorCard);

    auto *listCard = new QFrame(this);
    listCard->setObjectName(QStringLiteral("todoListCard"));
    auto *cardLayout = new QVBoxLayout(listCard);
    cardLayout->setContentsMargins(0, 0, 0, 0);
    cardLayout->setSpacing(0);
    m_scroll = new QScrollArea(listCard);
    m_scroll->setObjectName(QStringLiteral("todoItemList"));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_rowsHost = new QWidget(m_scroll);
    m_rowsHost->setObjectName(QStringLiteral("todoRowsHost"));
    m_rowsLayout = new QVBoxLayout(m_rowsHost);
    m_rowsLayout->setContentsMargins(4, 2, 4, 6);
    m_rowsLayout->setSpacing(0);
    m_scroll->setWidget(m_rowsHost);
    cardLayout->addWidget(m_scroll, 1);
    m_emptyLabel =
        new QLabel(QStringLiteral("还没有待办，点下方「新建待办」添加一条。"), listCard);
    m_emptyLabel->setObjectName(QStringLiteral("todoEmptyLabel"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);
    m_emptyLabel->setContentsMargins(16, 24, 16, 24);
    cardLayout->addWidget(m_emptyLabel);
    root->addWidget(listCard, 1);

    auto *footer = new QHBoxLayout;
    footer->setSpacing(10);
    m_addBtn = new QPushButton(QStringLiteral("新建待办"), this);
    m_addBtn->setObjectName(QStringLiteral("todoAddButton"));
    m_addBtn->setProperty("accent", true);
    footer->addWidget(m_addBtn);
    footer->addStretch(1);
    auto *hint = new QLabel(
        QStringLiteral("提醒开关、提前量与语音播报在 桌宠设置 → 功能 → 待办提醒"), this);
    hint->setObjectName(QStringLiteral("todoHintLabel"));
    hint->setWordWrap(true);
    footer->addWidget(hint, 1);
    root->addLayout(footer);

    connect(m_addBtn, &QPushButton::clicked, this, &TodoPanelDialog::beginAdd);
    connect(m_saveBtn, &QPushButton::clicked, this, &TodoPanelDialog::saveEditor);
    connect(m_cancelBtn, &QPushButton::clicked, this, &TodoPanelDialog::closeEditor);
    connect(m_titleEdit, &QLineEdit::textChanged, this, &TodoPanelDialog::syncSaveEnabled);
    connect(m_kindCombo, &QComboBox::currentIndexChanged, this,
            &TodoPanelDialog::syncDateVisibility);
    reloadItems();
    syncSaveEnabled();
}

void TodoPanelDialog::reloadItems() {
    while (m_rowsLayout->count() > 0) {
        QLayoutItem *entry = m_rowsLayout->takeAt(0);
        if (entry->widget() != nullptr)
            entry->widget()->deleteLater();  // 可能由行内按钮回调触发重建
        delete entry;
    }
    if (m_items.isEmpty()) {
        m_rowsHost->setVisible(false);
        m_emptyLabel->setVisible(true);
        m_scroll->setVisible(false);
    } else {
        m_emptyLabel->setVisible(false);
        m_scroll->setVisible(true);
        m_rowsHost->setVisible(true);
        for (int i = 0; i < m_items.size(); ++i) {
            if (i > 0)
                m_rowsLayout->addWidget(makeDivider(m_rowsHost));
            auto *row = new QFrame(m_rowsHost);
            row->setObjectName(QStringLiteral("todoRow"));
            rebuildRow(row, m_items.at(i), i == 0);
            m_rowsLayout->addWidget(row);
        }
    }
    m_rowsLayout->addStretch(1);
    refreshNextLabel();
}

void TodoPanelDialog::refreshNextLabel() {
    if (!m_reminderEnabled) {
        m_nextLabel->setText(
            QStringLiteral("提醒已关闭：可在 桌宠设置 → 功能 → 待办提醒 中开启"));
        return;
    }
    const QString summary = todo::summarizeNext(m_items, QDateTime::currentDateTime());
    m_nextLabel->setText(summary.isEmpty() ? QString()
                                           : QStringLiteral("下一条：%1").arg(summary));
}

void TodoPanelDialog::rebuildRow(QWidget *row, const todo::TodoItem &item, bool) {
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(12, 8, 12, 8);
    layout->setSpacing(10);
    auto *toggle = new QCheckBox(row);
    toggle->setObjectName(QStringLiteral("todoEnable_") + item.id);
    toggle->setChecked(item.enabled);
    toggle->setToolTip(QStringLiteral("启用/停用此待办"));
    toggle->setAccessibleName(item.title);
    toggle->setAccessibleDescription(QStringLiteral("启用或停用此待办"));
    const QString id = item.id;
    connect(toggle, &QCheckBox::toggled, this,
            [this, id](bool checked) { setItemEnabled(id, checked); });
    layout->addWidget(toggle);

    auto *textCol = new QVBoxLayout;
    textCol->setSpacing(1);
    auto *titleLabel = new QLabel(item.title, row);
    titleLabel->setWordWrap(true);
    if (!item.enabled)
        titleLabel->setProperty("muted", true);
    textCol->addWidget(titleLabel);
    auto *badge = new QLabel(badgeText(item), row);
    badge->setObjectName(QStringLiteral("todoBadgeLabel"));
    if (!item.enabled)
        badge->setProperty("muted", true);
    textCol->addWidget(badge);
    layout->addLayout(textCol, 1);

    auto *editBtn = new QPushButton(QStringLiteral("编辑"), row);
    editBtn->setObjectName(QStringLiteral("todoEdit_") + item.id);
    connect(editBtn, &QPushButton::clicked, this, [this, id]() { beginEdit(id); });
    layout->addWidget(editBtn);
    auto *deleteBtn = new QPushButton(QStringLiteral("删除"), row);
    deleteBtn->setObjectName(QStringLiteral("todoDelete_") + item.id);
    connect(deleteBtn, &QPushButton::clicked, this, [this, id]() { deleteItem(id); });
    layout->addWidget(deleteBtn);
}

void TodoPanelDialog::beginAdd() {
    m_editingId.clear();
    m_titleEdit->clear();
    m_kindCombo->setCurrentIndex(0);
    m_timeEdit->setTime(QTime(9, 0));
    m_dateEdit->setDate(QDate::currentDate());
    syncDateVisibility();
    m_editorCard->setVisible(true);
    m_addBtn->setEnabled(false);
    m_titleEdit->setFocus();
    syncSaveEnabled();
}

void TodoPanelDialog::beginEdit(const QString &itemId) {
    const todo::TodoItem *target = nullptr;
    for (const todo::TodoItem &item : m_items) {
        if (item.id == itemId) {
            target = &item;
            break;
        }
    }
    if (target == nullptr)
        return;
    m_editingId = itemId;
    m_titleEdit->setText(target->title);
    m_kindCombo->setCurrentIndex(target->kind == QLatin1String("daily") ? 1 : 0);
    const QStringList parts = target->time.split(QLatin1Char(':'));
    if (parts.size() == 2)
        m_timeEdit->setTime(QTime(parts.at(0).toInt(), parts.at(1).toInt()));
    const QDate day = QDate::fromString(target->date, QStringLiteral("yyyy-MM-dd"));
    m_dateEdit->setDate(day.isValid() ? day : QDate::currentDate());
    syncDateVisibility();
    m_editorCard->setVisible(true);
    m_addBtn->setEnabled(false);
    m_titleEdit->setFocus();
    syncSaveEnabled();
}

void TodoPanelDialog::closeEditor() {
    m_editingId.clear();
    m_editorCard->setVisible(false);
    m_addBtn->setEnabled(true);
}

void TodoPanelDialog::saveEditor() {
    const QString title = m_titleEdit->text().trimmed();
    if (title.isEmpty())
        return;
    const QString kind = m_kindCombo->currentData().toString();
    const QString timeText = m_timeEdit->time().toString(QStringLiteral("HH:mm"));
    const QString dateText =
        kind == QLatin1String("once") ? m_dateEdit->date().toString(QStringLiteral("yyyy-MM-dd"))
                                      : QString();
    QList<todo::TodoItem> next = m_items;
    if (!m_editingId.isEmpty()) {
        for (todo::TodoItem &item : next) {
            if (item.id != m_editingId)
                continue;
            item.title = title;
            item.kind = kind;
            item.time = timeText;
            item.date = dateText;
            // 内容/时间变更后重新武装，避免沿用旧触发戳漏提醒（旧版 save_editor 口径）。
            item.firedLeadSlot.clear();
            item.firedDueSlot.clear();
        }
    } else {
        if (next.size() >= todo::kTodoItemsLimit) {
            QMessageBox::warning(
                this, QStringLiteral("待办提醒"),
                QStringLiteral("待办最多只能有 %1 条，先删掉几条再添加。")
                    .arg(todo::kTodoItemsLimit));
            return;
        }
        next.append(todo::newTodoItem(title, kind, timeText, dateText));
    }
    if (!persist(next, QStringLiteral("保存失败")))
        return;  // 没落盘就不收编辑器：输入原样留着
    closeEditor();
    reloadItems();
}

void TodoPanelDialog::setItemEnabled(const QString &itemId, bool enabled) {
    QList<todo::TodoItem> next = m_items;
    for (todo::TodoItem &item : next) {
        if (item.id == itemId)
            item.enabled = enabled;
    }
    if (!persist(next, QStringLiteral("保存失败"))) {
        reloadItems();
        return;
    }
    reloadItems();
}

void TodoPanelDialog::deleteItem(const QString &itemId) {
    QList<todo::TodoItem> next;
    for (const todo::TodoItem &item : m_items) {
        if (item.id != itemId)
            next.append(item);
    }
    if (!persist(next, QStringLiteral("保存失败"))) {
        reloadItems();  // 没删掉：别收编辑器
        return;
    }
    if (m_editingId == itemId)
        closeEditor();
    reloadItems();
}

bool TodoPanelDialog::persist(const QList<todo::TodoItem> &nextItems,
                              const QString &failureTitle) {
    QString error;
    if (m_saveHandler) {
        if (!m_saveHandler(nextItems, &error)) {
            QMessageBox::warning(this, failureTitle,
                                 error.isEmpty() ? QStringLiteral("待办未能保存。") : error);
            return false;
        }
    }
    m_items = nextItems;
    return true;
}

void TodoPanelDialog::syncDateVisibility() {
    m_dateEdit->setVisible(m_kindCombo->currentData().toString() == QLatin1String("once"));
}

void TodoPanelDialog::syncSaveEnabled() {
    m_saveBtn->setEnabled(!m_titleEdit->text().trimmed().isEmpty());
}

}  // namespace pet
