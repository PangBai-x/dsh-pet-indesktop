#pragma once

#include <QJsonObject>
#include <QList>
#include <QWidget>

#include <functional>

#include "core/MenuLayout.h"

class QAction;
class QLabel;
class QMenu;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace pet {

/// 菜单布局编辑器（M4-T21，对齐旧版 `settings_menu_layout_editor.py` 的核心能力）：
/// 左侧树编辑（显示/隐藏、别名、顺序、子菜单、分割线、图标），右侧实时预览，
/// 顶部工具条。删除语义 = 隐藏（可再点「显示/隐藏」恢复）；子菜单/分割线可删。
/// 保存时由外层设置窗调用 `layoutOverride()`；与默认布局等价时返回空对象
/// （= 不覆写，对齐旧版「等于默认就存 None」口径）。
///
/// 图标（M4-T86，旧版「自定义」菜单）：选中动作 / 子菜单后「图标…」→ 内置图标、
/// 本地图片（≤ 5 MB，完整显示 / 裁切填满）、恢复默认名称与图标。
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
    QMenu *iconMenu() const { return m_iconMenu; }
    QMenu *moveMenu() const { return m_moveMenu; }

    // ---- 操作（也可供测试直接调用）----
    void moveSelected(int step);
    /// 非拖拽「移动到」：`targetId = "__root__"` 移到根菜单末尾，否则移到对应一级子菜单末尾。
    void moveSelectedTo(const QString &targetId);
    /// 状态列细分来源（返回非空则优先于「显示/隐藏」）：如「此平台不可用」「已停用」。
    void setStatusProvider(std::function<QString(const QString &actionId)> provider);
    void toggleSelectedVisible();
    void renameSelected();
    void insertSeparator();
    void createSubmenu();
    void deleteSelected();

    // ---- 图标（M4-T86）----
    /// 给当前选中项换内置图标：`default` 回默认、`none` 不显示、其余是内置图标名。
    /// 选中的不是动作 / 子菜单返回 false。
    bool setSelectedIcon(const QString &iconName);
    /// 给当前选中项换本地图片（`display` = contain / cover）。校验不过返回 false、
    /// 不改动；给用户看的原因用 `menuicons::customIconFileError(path)` 取。
    bool setSelectedFileIcon(const QString &path,
                             const QString &display = QStringLiteral("contain"));
    /// 当前选中项已是本地图片时切换显示方式（contain / cover）。
    void setSelectedFileDisplay(const QString &display);
    /// 当前选中项恢复默认名称与图标。
    void restoreSelectedPresentation();
    /// 按节点 id 直接改（旧版 `set_item_icon` / `set_item_file_icon`）；找不到返回 false。
    bool setItemIcon(const QString &id, const QString &iconName);
    bool setItemFileIcon(const QString &id, const QString &path,
                         const QString &display = QStringLiteral("contain"));

signals:
    void layoutChanged();

private:
    void rebuildTree();
    void rebuildPreview();
    void updateButtons();
    void afterChange();
    QTreeWidgetItem *addItem(QTreeWidgetItem *parent, const menulayout::Node &node,
                             const QString &parentName = QStringLiteral("根菜单"));
    QList<int> currentIndexPath() const;
    void restoreIndexPath();
    bool locate(const QList<int> &path, QList<menulayout::Node> **listOut, int *indexOut);
    QString nextSeparatorId() const;
    bool selectNode(const QString &id);
    bool selectedNode(menulayout::Node **nodeOut);
    QIcon itemIcon(const menulayout::Node &node) const;
    void updateIconMenu();
    void rebuildMoveMenu();
    void chooseBuiltinIcon();
    void chooseFileIcon();

    QList<menulayout::Node> m_nodes;
    QList<int> m_selectionPath;  ///< 选中项的下标路径（跨重建恢复选中）
    QTreeWidget *m_tree = nullptr;
    QTreeWidget *m_preview = nullptr;
    QLabel *m_hint = nullptr;
    QPushButton *m_up = nullptr;
    QPushButton *m_down = nullptr;
    QPushButton *m_move = nullptr;
    QMenu *m_moveMenu = nullptr;
    QPushButton *m_toggle = nullptr;
    QPushButton *m_rename = nullptr;
    QPushButton *m_icon = nullptr;
    QPushButton *m_separator = nullptr;
    QPushButton *m_submenu = nullptr;
    QPushButton *m_delete = nullptr;
    QPushButton *m_reset = nullptr;
    QMenu *m_iconMenu = nullptr;
    QMenu *m_displayMenu = nullptr;
    QAction *m_builtinIconAction = nullptr;
    QAction *m_fileIconAction = nullptr;
    QAction *m_containAction = nullptr;
    QAction *m_coverAction = nullptr;
    QAction *m_restoreAction = nullptr;
    std::function<QString(const QString &)> m_statusProvider;
    bool m_rebuilding = false;
};

}  // namespace pet
