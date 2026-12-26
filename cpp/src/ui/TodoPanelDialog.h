#pragma once

#include <QDialog>
#include <QList>
#include <QString>

#include <functional>

#include "core/TodoReminder.h"

class QCheckBox;
class QComboBox;
class QDateEdit;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QTimeEdit;
class QVBoxLayout;
class QWidget;

namespace pet {

/// 待办管理面板（M4-T12c；4.4.197 按旧版 `pet/todo/panel.py::TodoPanelDialog`
/// 补齐交互）：非模态、新建/编辑走内嵌编辑卡、每条待办一行（启用开关 + 标题 +
/// 徽标 + 编辑/删除）、增删改即时落盘、空态提示与「下一条」摘要。
///
/// 落盘由控制器注入 `SaveHandler`（返回 false + 错误文案 → 弹「保存失败」，
/// 编辑器保持打开、输入不丢）；面板只维护内存副本与展示。
class TodoPanelDialog : public QDialog {
    Q_OBJECT

public:
    using SaveHandler =
        std::function<bool(const QList<todo::TodoItem> &items, QString *errorMessage)>;

    explicit TodoPanelDialog(const QList<todo::TodoItem> &items, QWidget *parent = nullptr,
                             bool reminderEnabled = true);

    void setSaveHandler(SaveHandler handler) { m_saveHandler = std::move(handler); }
    QList<todo::TodoItem> items() const { return m_items; }

    /// 旧版 `_badge_text`：每天 HH:mm / 已过期 / M月D日 HH:mm（仅供测试与行渲染共用）。
    static QString badgeText(const todo::TodoItem &item, const QDate &today = QDate::currentDate());

private slots:
    void beginAdd();
    void beginEdit(const QString &itemId);
    void saveEditor();
    void closeEditor();
    void setItemEnabled(const QString &itemId, bool enabled);
    void deleteItem(const QString &itemId);

private:
    void reloadItems();
    void refreshNextLabel();
    void rebuildRow(QWidget *row, const todo::TodoItem &item, bool first);
    void syncDateVisibility();
    void syncSaveEnabled();
    bool persist(const QList<todo::TodoItem> &nextItems, const QString &failureTitle);

    QList<todo::TodoItem> m_items;
    SaveHandler m_saveHandler;
    bool m_reminderEnabled = true;
    QString m_editingId;

    QFrame *m_editorCard = nullptr;
    QLineEdit *m_titleEdit = nullptr;
    QComboBox *m_kindCombo = nullptr;
    QTimeEdit *m_timeEdit = nullptr;
    QDateEdit *m_dateEdit = nullptr;
    QPushButton *m_cancelBtn = nullptr;
    QPushButton *m_saveBtn = nullptr;

    QScrollArea *m_scroll = nullptr;
    QWidget *m_rowsHost = nullptr;
    QVBoxLayout *m_rowsLayout = nullptr;
    QLabel *m_emptyLabel = nullptr;

    QLabel *m_nextLabel = nullptr;
    QPushButton *m_addBtn = nullptr;
};

}  // namespace pet
