#pragma once

#include <QDialog>
#include <QList>

#include "core/TodoReminder.h"

class QLabel;
class QListWidget;
class QPushButton;

namespace pet {

/// 待办面板（M4-T12c）：条目清单 + 新建/编辑/删除/启用切换（旧版 todo/panel.py
/// 的 C++ 极简版；保存走整体替换 + TodoStore 落盘，返回是否成功）。
/// 4.4.195：补齐「下一条」摘要与确定/取消按钮（此前只有关闭按钮导致 exec() 永远
/// 不是 Accepted、整表保存被丢弃），编辑条目时清空已触发戳（旧版 save_editor 口径）。
class TodoPanelDialog : public QDialog {
    Q_OBJECT

public:
    explicit TodoPanelDialog(const QList<todo::TodoItem> &items, QWidget *parent = nullptr,
                             bool reminderEnabled = true);

    QList<todo::TodoItem> items() const { return m_items; }

private slots:
    void addItem();
    void editItem();
    void removeItem();
    void toggleEnabled();

private:
    void reloadList();
    int currentRow() const;

    QList<todo::TodoItem> m_items;
    QListWidget *m_list = nullptr;
    QLabel *m_nextLabel = nullptr;  ///< 「下一条：…」摘要（旧版 _refresh_next_label）
    QPushButton *m_add = nullptr;
    QPushButton *m_edit = nullptr;
    QPushButton *m_remove = nullptr;
    QPushButton *m_toggle = nullptr;
    bool m_reminderEnabled = true;
    bool m_dirty = false;
};

}  // namespace pet
