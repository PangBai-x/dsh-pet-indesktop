#pragma once

#include <QJsonObject>
#include <QList>
#include <QWidget>

#include "core/MenuLayout.h"

class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace pet {

/// 菜单布局编辑器（M4-T21，对齐旧版 `settings_menu_layout_editor.py` 的核心能力）：
/// 左侧树编辑（显示/隐藏、别名、顺序、子菜单、分割线），右侧实时预览，
/// 顶部工具条。删除语义 = 隐藏（可再点「显示/隐藏」恢复）；子菜单/分割线可删。
/// 保存时由外层设置窗调用 `layoutOverride()`；与默认布局等价时返回空对象
/// （= 不覆写，对齐旧版「等于默认就存 None」口径）。
class MenuLayoutEditor : public QWidget {
    Q_OBJECT
public:
    explicit MenuLayoutEditor(QWidget *parent = nullptr);

    /// 载入用户覆写（空对象 = 默认布局）。
    void setLayoutOverride(const QJsonObject &overrideLayout);
    /// 当前编辑结果：空对象 = 与内置默认布局等价（没有覆写）。
    QJsonObject layoutOverride() const;
    void resetToDefault();

    /// 供测试/调试：当前节点树（已清洗、可编辑形态）。
    QList<menulayout::Node> nodes() const { return m_nodes; }
    QTreeWidget *treeWidget() const { return m_tree; }
    QTreeWidget *previewWidget() const { return m_preview; }

    // ---- 操作（也可供测试直接调用）----
    void moveSelected(int step);
    void toggleSelectedVisible();
    void renameSelected();
    void insertSeparator();
    void createSubmenu();
    void deleteSelected();

signals:
    void layoutChanged();

private:
    void rebuildTree();
    void rebuildPreview();
    void updateButtons();
    void afterChange();
    QTreeWidgetItem *addItem(QTreeWidgetItem *parent, const menulayout::Node &node);
    QList<int> currentIndexPath() const;
    void restoreIndexPath();
    bool locate(const QList<int> &path, QList<menulayout::Node> **listOut, int *indexOut);
    QString nextSeparatorId() const;

    QList<menulayout::Node> m_nodes;
    QList<int> m_selectionPath;  ///< 选中项的下标路径（跨重建恢复选中）
    QTreeWidget *m_tree = nullptr;
    QTreeWidget *m_preview = nullptr;
    QLabel *m_hint = nullptr;
    QPushButton *m_up = nullptr;
    QPushButton *m_down = nullptr;
    QPushButton *m_toggle = nullptr;
    QPushButton *m_rename = nullptr;
    QPushButton *m_separator = nullptr;
    QPushButton *m_submenu = nullptr;
    QPushButton *m_delete = nullptr;
    QPushButton *m_reset = nullptr;
    bool m_rebuilding = false;
};

}  // namespace pet
