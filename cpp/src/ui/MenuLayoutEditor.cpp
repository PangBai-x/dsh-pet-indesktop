#include "ui/MenuLayoutEditor.h"

#include <QAction>
#include <QBrush>
#include <QGridLayout>
#include <QColor>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QInputDialog>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QSplitter>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <functional>
#include <utility>

#include "core/MenuIcons.h"

namespace pet {

namespace {

/// 编辑器树 / 预览里的图标槽位（设置窗是浅色底：固定浅色描边灰）。
constexpr int kEditorIconSize = 16;
constexpr const char *kImageNameFilter =
    "图片文件 (*.png *.jpg *.jpeg *.webp *.bmp *.gif *.tif *.tiff)";

QColor editorStroke()
{
    return QColor(QStringLiteral("#595959"));
}

QJsonObject dataOf(const menulayout::Node &node)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("type"), node.type);
    obj.insert(QStringLiteral("id"), node.id);
    obj.insert(QStringLiteral("label"), node.label);
    obj.insert(QStringLiteral("visible"), node.visible);
    obj.insert(QStringLiteral("alias"), node.alias);
    obj.insert(QStringLiteral("section"), node.section);
    if (node.hasIcon)
        obj.insert(QStringLiteral("icon"), menulayout::iconToJson(node.icon));
    return obj;
}

menulayout::Node nodeFromData(const QJsonObject &data)
{
    menulayout::Node node;
    node.type = data.value(QStringLiteral("type")).toString();
    node.id = data.value(QStringLiteral("id")).toString();
    node.label = data.value(QStringLiteral("label")).toString();
    node.visible = data.value(QStringLiteral("visible")).toBool(true);
    node.alias = data.value(QStringLiteral("alias")).toString();
    node.section = data.value(QStringLiteral("section")).toString();
    if (data.contains(QStringLiteral("icon"))) {
        node.hasIcon = true;
        node.icon = menulayout::iconFromJson(data.value(QStringLiteral("icon")));
    }
    return node;
}

/// 本地图片路径规整（旧版 `Path(path).expanduser().resolve()`）：存进布局的是绝对路径。
QString normalizedIconPath(const QString &path)
{
    QString expanded = path;
    if (expanded.startsWith(QLatin1String("~/")))
        expanded = QDir::homePath() + expanded.mid(1);
    return QDir::cleanPath(QFileInfo(expanded).absoluteFilePath());
}

QString displayNameOf(const menulayout::Node &node)
{
    if (!node.alias.isEmpty())
        return node.alias;
    if (node.type == QLatin1String(menulayout::kTypeSubmenu))
        return node.label;
    if (node.type == QLatin1String(menulayout::kTypeSeparator))
        return QStringLiteral("────────");
    return menulayout::defaultLabel(node.id);
}

menulayout::Node nodeFromItem(const QTreeWidgetItem *item)
{
    menulayout::Node node = nodeFromData(item->data(0, Qt::UserRole).toJsonObject());
    for (int i = 0; i < item->childCount(); ++i)
        node.children.append(nodeFromItem(item->child(i)));
    return node;
}

QList<menulayout::Node> readTree(const QTreeWidget *tree)
{
    QList<menulayout::Node> nodes;
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
        nodes.append(nodeFromItem(tree->topLevelItem(i)));
    return nodes;
}

/// 清洗拖拽后的树：子菜单最多一层（更深层的子菜单被拆散，子项提升）；动作/
/// 分隔线下的子项提升到同级紧随其后。
QList<menulayout::Node> sanitizeForEditor(const QList<menulayout::Node> &nodes, int depth)
{
    QList<menulayout::Node> out;
    for (const menulayout::Node &node : nodes) {
        if (node.type == QLatin1String(menulayout::kTypeSubmenu) && depth >= 1) {
            out.append(sanitizeForEditor(node.children, depth));
            continue;
        }
        menulayout::Node copy = node;
        if (node.type == QLatin1String(menulayout::kTypeSubmenu)) {
            copy.children = sanitizeForEditor(node.children, depth + 1);
        } else if (!node.children.isEmpty()) {
            copy.children.clear();
            out.append(copy);
            out.append(sanitizeForEditor(node.children, depth));
            continue;
        }
        out.append(copy);
    }
    return out;
}

void collectNodeIds(const QList<menulayout::Node> &nodes, QSet<QString> &ids)
{
    for (const menulayout::Node &node : nodes) {
        ids.insert(node.id);
        collectNodeIds(node.children, ids);
    }
}

}  // namespace

MenuLayoutEditor::MenuLayoutEditor(QWidget *parent) : QWidget(parent)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(6);

    // ---- 工具条（两行网格：窄窗下也不会被挤扁）----
    auto *bar = new QGridLayout();
    bar->setContentsMargins(0, 0, 0, 0);
    bar->setHorizontalSpacing(6);
    bar->setVerticalSpacing(6);
    int buttonIndex = 0;
    auto makeButton = [this, bar, &buttonIndex](const QString &text, const QString &tip) {
        auto *button = new QPushButton(text, this);
        button->setAutoDefault(false);
        button->setDefault(false);
        button->setToolTip(tip);
        bar->addWidget(button, buttonIndex / 4, buttonIndex % 4);
        ++buttonIndex;
        return button;
    };
    m_up = makeButton(QStringLiteral("上移"), QStringLiteral("把选中的菜单项往上挪一位"));
    m_down = makeButton(QStringLiteral("下移"), QStringLiteral("把选中的菜单项往下挪一位"));
    m_move = makeButton(QStringLiteral("移动到"),
                        QStringLiteral("不靠拖拽，把选中菜单项移到根菜单或某个一级子菜单"));
    m_toggle = makeButton(QStringLiteral("显示/隐藏"),
                          QStringLiteral("切换选中项是否出现在右键菜单里"));
    m_rename = makeButton(QStringLiteral("改名…"),
                          QStringLiteral("给选中项换个别名（留空恢复默认名）"));
    m_icon = makeButton(QStringLiteral("图标…"),
                        QStringLiteral("给选中的菜单项或子菜单换图标：内置图标、本地图片"
                                       "（最大 5 MB），或恢复默认名称与图标"));
    m_separator = makeButton(QStringLiteral("加分割线"),
                             QStringLiteral("在选中项后面插入一条分割线"));
    m_submenu = makeButton(QStringLiteral("新建子菜单…"),
                           QStringLiteral("新建一个一级子菜单（再把它拖到菜单项上收纳）"));
    m_delete = makeButton(QStringLiteral("删除"),
                          QStringLiteral("删除选中的子菜单或分割线（动作请用显示/隐藏）"));
    m_reset = makeButton(QStringLiteral("恢复默认"),
                         QStringLiteral("丢弃自定义布局，恢复内置默认菜单"));
    for (int column = 0; column < 4; ++column)
        bar->setColumnStretch(column, 1);
    root->addLayout(bar);

    // 「图标…」弹出菜单（旧版「自定义」菜单里与图标有关的四项）
    m_iconMenu = new QMenu(this);
    m_iconMenu->setObjectName(QStringLiteral("menuIconMenu"));
    m_builtinIconAction = m_iconMenu->addAction(QStringLiteral("选择内置图标…"));
    m_builtinIconAction->setObjectName(QStringLiteral("menuIconBuiltin"));
    m_fileIconAction = m_iconMenu->addAction(QStringLiteral("选择图片文件…（最大 5 MB）"));
    m_fileIconAction->setObjectName(QStringLiteral("menuIconFile"));
    m_fileIconAction->setToolTip(
        QStringLiteral("支持 PNG、JPG、WebP、BMP、GIF、TIFF；作为静态方形菜单图标显示"));
    m_displayMenu = m_iconMenu->addMenu(QStringLiteral("图片显示方式"));
    m_displayMenu->setObjectName(QStringLiteral("menuIconDisplayMenu"));
    m_containAction = m_displayMenu->addAction(QStringLiteral("完整显示"));
    m_containAction->setObjectName(QStringLiteral("menuIconContain"));
    m_containAction->setCheckable(true);
    m_coverAction = m_displayMenu->addAction(QStringLiteral("裁切填满"));
    m_coverAction->setObjectName(QStringLiteral("menuIconCover"));
    m_coverAction->setCheckable(true);
    m_iconMenu->addSeparator();
    m_restoreAction = m_iconMenu->addAction(QStringLiteral("恢复默认名称与图标"));
    m_restoreAction->setObjectName(QStringLiteral("menuIconRestore"));
    connect(m_builtinIconAction, &QAction::triggered, this, &MenuLayoutEditor::chooseBuiltinIcon);
    connect(m_fileIconAction, &QAction::triggered, this, &MenuLayoutEditor::chooseFileIcon);
    connect(m_containAction, &QAction::triggered, this,
            [this]() { setSelectedFileDisplay(QStringLiteral("contain")); });
    connect(m_coverAction, &QAction::triggered, this,
            [this]() { setSelectedFileDisplay(QStringLiteral("cover")); });
    connect(m_restoreAction, &QAction::triggered, this,
            &MenuLayoutEditor::restoreSelectedPresentation);
    connect(m_icon, &QPushButton::clicked, this, [this]() {
        m_iconMenu->popup(m_icon->mapToGlobal(QPoint(0, m_icon->height())));
    });

    // 「移动到」弹出菜单（旧版非拖拽跨子菜单移动，aboutToShow 时按当前子菜单重建）
    m_moveMenu = new QMenu(this);
    m_moveMenu->setObjectName(QStringLiteral("menuLayoutMoveMenu"));
    connect(m_moveMenu, &QMenu::aboutToShow, this, &MenuLayoutEditor::rebuildMoveMenu);
    connect(m_move, &QPushButton::clicked, this, [this]() {
        rebuildMoveMenu();
        m_moveMenu->popup(m_move->mapToGlobal(QPoint(0, m_move->height())));
    });

    m_hint = new QLabel(QStringLiteral("拖拽或点「移动到」调整顺序与归属；把菜单项移入子菜单即可收纳。"
                                       "状态列区分「布局」「此平台不可用」「已停用」「已隐藏」「已启用」，"
                                       "「隐藏」的项不会出现在右键菜单里，随时可以再显示。"),
                        this);
    m_hint->setObjectName(QStringLiteral("settingHint"));
    m_hint->setWordWrap(true);
    root->addWidget(m_hint);

    // ---- 树 + 预览 ----
    auto *split = new QSplitter(Qt::Horizontal, this);
    split->setObjectName(QStringLiteral("menuEditorSplit"));
    m_tree = new QTreeWidget(split);
    m_tree->setObjectName(QStringLiteral("menuLayoutTree"));
    m_tree->setHeaderLabels({QStringLiteral("菜单项"), QStringLiteral("状态"),
                             QStringLiteral("位置")});
    m_tree->setColumnWidth(0, 230);
    m_tree->setColumnWidth(1, 96);
    m_tree->setColumnWidth(2, 96);
    m_tree->setUniformRowHeights(true);
    m_tree->setIndentation(16);
    m_tree->setDragDropMode(QAbstractItemView::InternalMove);
    m_tree->setDefaultDropAction(Qt::MoveAction);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->header()->setStretchLastSection(false);
    split->addWidget(m_tree);

    m_preview = new QTreeWidget(split);
    m_preview->setObjectName(QStringLiteral("menuLayoutPreview"));
    m_preview->setHeaderHidden(true);
    m_preview->setUniformRowHeights(true);
    m_preview->setIndentation(16);
    m_preview->setFocusPolicy(Qt::NoFocus);
    split->addWidget(m_preview);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    split->setMinimumHeight(300);
    root->addWidget(split, 1);

    connect(m_up, &QPushButton::clicked, this, [this]() { moveSelected(-1); });
    connect(m_down, &QPushButton::clicked, this, [this]() { moveSelected(+1); });
    connect(m_toggle, &QPushButton::clicked, this, &MenuLayoutEditor::toggleSelectedVisible);
    connect(m_rename, &QPushButton::clicked, this, &MenuLayoutEditor::renameSelected);
    connect(m_separator, &QPushButton::clicked, this, &MenuLayoutEditor::insertSeparator);
    connect(m_submenu, &QPushButton::clicked, this, &MenuLayoutEditor::createSubmenu);
    connect(m_delete, &QPushButton::clicked, this, &MenuLayoutEditor::deleteSelected);
    connect(m_reset, &QPushButton::clicked, this, [this]() { resetToDefault(); });
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this]() {
        if (m_rebuilding)
            return;
        m_selectionPath = currentIndexPath();
        updateButtons();
    });
    // 拖拽改结构后：读树 → 清洗 → 重建（单次延迟，避免在拖拽回调里重建树）。
    connect(m_tree->model(), &QAbstractItemModel::rowsMoved, this, [this]() {
        if (m_rebuilding)
            return;
        QTimer::singleShot(0, this, [this]() {
            if (m_rebuilding)
                return;
            m_nodes = sanitizeForEditor(readTree(m_tree), 0);
            m_selectionPath.clear();
            rebuildTree();
            rebuildPreview();
            updateButtons();
            emit layoutChanged();
        });
    });

    setLayoutOverride(QJsonObject());
    m_selectionPath = currentIndexPath();  // Qt 建树时可能自动选中首项，但不会发 currentItemChanged
}

void MenuLayoutEditor::setLayoutOverride(const QJsonObject &overrideLayout)
{
    m_nodes = menulayout::editableNodes(overrideLayout);
    m_selectionPath.clear();
    rebuildTree();
    rebuildPreview();
    updateButtons();
}

QJsonObject MenuLayoutEditor::layoutOverride() const
{
    if (menulayout::nodesEqual(m_nodes, menulayout::defaultNodes()))
        return {};
    return menulayout::toOverrideLayout(m_nodes);
}

void MenuLayoutEditor::resetToDefault()
{
    m_nodes = menulayout::defaultNodes();
    m_selectionPath.clear();
    rebuildTree();
    rebuildPreview();
    updateButtons();
    emit layoutChanged();
}

QTreeWidgetItem *MenuLayoutEditor::addItem(QTreeWidgetItem *parent, const menulayout::Node &node,
                                           const QString &parentName)
{
    auto *item = new QTreeWidgetItem();
    item->setText(0, displayNameOf(node));
    item->setData(0, Qt::UserRole, dataOf(node));
    if (node.type != QLatin1String(menulayout::kTypeSeparator))
        item->setIcon(0, itemIcon(node));
    // 状态列细分（旧版 _on_changed）：布局 / 此平台不可用 / 已隐藏 / 已停用 / 已启用
    QString status;
    if (node.type == QLatin1String(menulayout::kTypeSeparator))
        status = QStringLiteral("布局");
    else if (node.type == QLatin1String(menulayout::kTypeAction) && m_statusProvider)
        status = m_statusProvider(node.id).trimmed();
    if (status.isEmpty())
        status = node.visible ? QStringLiteral("已启用") : QStringLiteral("已隐藏");
    item->setText(1, status);
    item->setText(2, parentName);
    if (!node.visible || status == QLatin1String("已停用")
        || status == QLatin1String("此平台不可用"))
        item->setForeground(0, QBrush(QColor(150, 156, 168)));
    const bool isSubmenu = node.type == QLatin1String(menulayout::kTypeSubmenu);
    item->setFlags(isSubmenu ? (Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled
                                | Qt::ItemIsDropEnabled)
                             : (Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled));
    if (parent != nullptr)
        parent->addChild(item);
    else
        m_tree->addTopLevelItem(item);
    for (const menulayout::Node &child : node.children)
        addItem(item, child, displayNameOf(node));
    if (isSubmenu)
        item->setExpanded(true);
    return item;
}

void MenuLayoutEditor::rebuildTree()
{
    m_rebuilding = true;
    m_tree->clear();
    for (const menulayout::Node &node : m_nodes)
        addItem(nullptr, node);
    restoreIndexPath();
    m_rebuilding = false;
}

QList<int> MenuLayoutEditor::currentIndexPath() const
{
    QList<int> path;
    QTreeWidgetItem *item = m_tree->currentItem();
    while (item != nullptr) {
        QTreeWidgetItem *parent = item->parent();
        if (parent != nullptr)
            path.prepend(parent->indexOfChild(item));
        else
            path.prepend(m_tree->indexOfTopLevelItem(item));
        item = parent;
    }
    return path;
}

void MenuLayoutEditor::restoreIndexPath()
{
    if (m_selectionPath.isEmpty())
        return;
    QTreeWidgetItem *item = nullptr;
    for (int depth = 0; depth < m_selectionPath.size(); ++depth) {
        const int index = m_selectionPath.at(depth);
        if (depth == 0) {
            if (index < 0 || index >= m_tree->topLevelItemCount())
                return;
            item = m_tree->topLevelItem(index);
        } else {
            if (item == nullptr || index < 0 || index >= item->childCount())
                return;
            item = item->child(index);
        }
    }
    if (item != nullptr)
        m_tree->setCurrentItem(item);
}

void MenuLayoutEditor::rebuildPreview()
{
    m_preview->clear();
    std::function<void(QTreeWidgetItem *, const QList<menulayout::Node> &)> append =
        [&](QTreeWidgetItem *parent, const QList<menulayout::Node> &nodes) {
            for (const menulayout::Node &node : nodes) {
                if (!node.visible)
                    continue;
                QTreeWidgetItem *out = nullptr;
                if (node.type == QLatin1String(menulayout::kTypeSeparator)) {
                    out = new QTreeWidgetItem({QStringLiteral("────────")});
                } else if (node.type == QLatin1String(menulayout::kTypeSubmenu)) {
                    if (node.children.isEmpty())
                        continue;
                    out = new QTreeWidgetItem(
                        {node.alias.isEmpty() ? node.label : node.alias});
                } else {
                    out = new QTreeWidgetItem({displayNameOf(node)});
                }
                out->setFlags(Qt::NoItemFlags);
                if (node.type != QLatin1String(menulayout::kTypeSeparator))
                    out->setIcon(0, itemIcon(node));
                if (parent != nullptr)
                    parent->addChild(out);
                else
                    m_preview->addTopLevelItem(out);
                if (node.type == QLatin1String(menulayout::kTypeSubmenu))
                    append(out, node.children);
            }
        };
    append(nullptr, m_nodes);
    m_preview->expandAll();
}

void MenuLayoutEditor::updateButtons()
{
    const QTreeWidgetItem *item = m_tree->currentItem();
    const QJsonObject itemData =
        item != nullptr ? item->data(0, Qt::UserRole).toJsonObject() : QJsonObject();
    const QString type = itemData.value(QStringLiteral("type")).toString();
    const bool has = item != nullptr;
    const bool isAction = type == QLatin1String(menulayout::kTypeAction);
    const bool isSubmenu = type == QLatin1String(menulayout::kTypeSubmenu);
    const bool isSeparator = type == QLatin1String(menulayout::kTypeSeparator);
    m_up->setEnabled(has);
    m_down->setEnabled(has);
    m_move->setEnabled(has);
    m_toggle->setEnabled(has);
    m_rename->setEnabled(isAction || isSubmenu);
    m_delete->setEnabled(isSubmenu || isSeparator);
    m_separator->setEnabled(true);
    updateIconMenu();
}

void MenuLayoutEditor::updateIconMenu()
{
    const QTreeWidgetItem *item = m_tree->currentItem();
    const QJsonObject itemData =
        item != nullptr ? item->data(0, Qt::UserRole).toJsonObject() : QJsonObject();
    const QString type = itemData.value(QStringLiteral("type")).toString();
    const bool iconable = item != nullptr
                          && (type == QLatin1String(menulayout::kTypeAction)
                              || type == QLatin1String(menulayout::kTypeSubmenu));
    const menulayout::Node node = nodeFromData(itemData);
    const bool isFile = iconable && node.hasIcon
                        && node.icon.kind == menulayout::IconOverride::Kind::File;
    m_icon->setEnabled(iconable);
    m_restoreAction->setEnabled(iconable);
    // 显示方式只对本地图片图标有意义
    m_displayMenu->setEnabled(isFile);
    m_containAction->setEnabled(isFile);
    m_coverAction->setEnabled(isFile);
    m_containAction->setChecked(isFile && node.icon.display != QLatin1String("cover"));
    m_coverAction->setChecked(isFile && node.icon.display == QLatin1String("cover"));
}

QIcon MenuLayoutEditor::itemIcon(const menulayout::Node &node) const
{
    return menuicons::resolveIcon(node.id, node.icon, editorStroke(),
                                  m_tree->devicePixelRatioF(), kEditorIconSize);
}

bool MenuLayoutEditor::selectedNode(menulayout::Node **nodeOut)
{
    QList<menulayout::Node> *list = nullptr;
    int index = -1;
    if (!locate(m_selectionPath, &list, &index))
        return false;
    if ((*list)[index].type == QLatin1String(menulayout::kTypeSeparator))
        return false;  // 分割线没有图标
    *nodeOut = &(*list)[index];
    return true;
}

bool MenuLayoutEditor::selectNode(const QString &id)
{
    std::function<bool(QList<menulayout::Node> &, QList<int> &)> find =
        [&](QList<menulayout::Node> &list, QList<int> &path) -> bool {
        for (int i = 0; i < list.size(); ++i) {
            if (list.at(i).type == QLatin1String(menulayout::kTypeSeparator))
                continue;
            path.append(i);
            if (list.at(i).id == id || find(list[i].children, path))
                return true;
            path.removeLast();
        }
        return false;
    };
    QList<int> path;
    if (!find(m_nodes, path))
        return false;
    m_selectionPath = path;
    // 同步树上的当前项（按路径选中；重建后会按 m_selectionPath 恢复）。
    restoreIndexPath();
    return true;
}

bool MenuLayoutEditor::setSelectedIcon(const QString &iconName)
{
    menulayout::Node *node = nullptr;
    if (!selectedNode(&node))
        return false;
    node->hasIcon = iconName != QLatin1String("default");
    node->icon = node->hasIcon ? menulayout::iconFromJson(QJsonValue(iconName))
                               : menulayout::IconOverride();
    afterChange();
    return true;
}

bool MenuLayoutEditor::setSelectedFileIcon(const QString &path, const QString &display)
{
    menulayout::Node *node = nullptr;
    if (!selectedNode(&node))
        return false;
    const QString absolute = normalizedIconPath(path);
    if (!menuicons::customIconFileError(absolute).isEmpty())
        return false;
    node->hasIcon = true;
    node->icon.kind = menulayout::IconOverride::Kind::File;
    node->icon.path = absolute;
    node->icon.display = display == QLatin1String("cover") ? QStringLiteral("cover")
                                                           : QStringLiteral("contain");
    afterChange();
    return true;
}

void MenuLayoutEditor::setSelectedFileDisplay(const QString &display)
{
    menulayout::Node *node = nullptr;
    if (!selectedNode(&node) || !node->hasIcon
        || node->icon.kind != menulayout::IconOverride::Kind::File)
        return;
    setSelectedFileIcon(node->icon.path, display);
}

void MenuLayoutEditor::restoreSelectedPresentation()
{
    menulayout::Node *node = nullptr;
    if (!selectedNode(&node))
        return;
    node->alias.clear();
    node->hasIcon = false;
    node->icon = menulayout::IconOverride();
    afterChange();
}

bool MenuLayoutEditor::setItemIcon(const QString &id, const QString &iconName)
{
    return selectNode(id) && setSelectedIcon(iconName);
}

bool MenuLayoutEditor::setItemFileIcon(const QString &id, const QString &path,
                                       const QString &display)
{
    return selectNode(id) && setSelectedFileIcon(path, display);
}

void MenuLayoutEditor::chooseBuiltinIcon()
{
    menulayout::Node *node = nullptr;
    if (!selectedNode(&node))
        return;
    const QList<menulayout::IconChoice> &choices = menulayout::builtinIconChoices();
    QStringList labels;
    int current = 0;  // 默认落在「默认图标」
    for (int i = 0; i < choices.size(); ++i) {
        labels.append(choices.at(i).label);
        if (node->hasIcon && node->icon.kind == menulayout::IconOverride::Kind::Builtin
            && node->icon.name == choices.at(i).name)
            current = i;
    }
    bool ok = false;
    const QString selected = QInputDialog::getItem(
        this, QStringLiteral("更换菜单图标"), QStringLiteral("图标"), labels, current, false, &ok);
    if (!ok)
        return;
    for (const menulayout::IconChoice &choice : choices) {
        if (choice.label == selected) {
            setSelectedIcon(choice.name);
            return;
        }
    }
}

void MenuLayoutEditor::chooseFileIcon()
{
    const QString selected = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择菜单图标"), QDir::homePath(), QLatin1String(kImageNameFilter));
    if (selected.isEmpty())
        return;
    const QString error = menuicons::customIconFileError(normalizedIconPath(selected));
    if (!error.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("无法使用此图标"), error);
        return;
    }
    setSelectedFileIcon(selected, QStringLiteral("contain"));
}

void MenuLayoutEditor::afterChange()
{
    rebuildTree();
    rebuildPreview();
    updateButtons();
    emit layoutChanged();
}

bool MenuLayoutEditor::locate(const QList<int> &path, QList<menulayout::Node> **listOut,
                              int *indexOut)
{
    if (path.isEmpty())
        return false;
    QList<menulayout::Node> *current = &m_nodes;
    for (int i = 0; i < path.size() - 1; ++i) {
        const int index = path.at(i);
        if (index < 0 || index >= current->size())
            return false;
        current = &(*current)[index].children;
    }
    const int last = path.last();
    if (last < 0 || last >= current->size())
        return false;
    *listOut = current;
    *indexOut = last;
    return true;
}

QString MenuLayoutEditor::nextSeparatorId() const
{
    QSet<QString> ids;
    collectNodeIds(m_nodes, ids);
    int counter = 1;
    while (ids.contains(QStringLiteral("user.separator-%1").arg(counter)))
        ++counter;
    return QStringLiteral("user.separator-%1").arg(counter);
}

void MenuLayoutEditor::moveSelected(int step)
{
    QList<menulayout::Node> *list = nullptr;
    int index = -1;
    if (!locate(m_selectionPath, &list, &index))
        return;
    const int target = index + step;
    if (target < 0 || target >= list->size())
        return;
    list->swapItemsAt(index, target);
    m_selectionPath.last() = target;
    afterChange();
}

void MenuLayoutEditor::setStatusProvider(std::function<QString(const QString &)> provider)
{
    m_statusProvider = std::move(provider);
    rebuildTree();  // 只刷新状态列，不改布局
}

void MenuLayoutEditor::rebuildMoveMenu()
{
    m_moveMenu->clear();
    QAction *root = m_moveMenu->addAction(QStringLiteral("根菜单"));
    root->setObjectName(QStringLiteral("menuMoveRoot"));
    connect(root, &QAction::triggered, this,
            [this]() { moveSelectedTo(QStringLiteral("__root__")); });
    for (const menulayout::Node &node : m_nodes) {
        if (node.type != QLatin1String(menulayout::kTypeSubmenu))
            continue;
        QAction *act = m_moveMenu->addAction(displayNameOf(node));
        connect(act, &QAction::triggered, this,
                [this, id = node.id]() { moveSelectedTo(id); });
    }
}

void MenuLayoutEditor::moveSelectedTo(const QString &targetId)
{
    const bool toRoot = targetId == QLatin1String("__root__");
    int targetIdx = -1;
    if (!toRoot) {
        for (int i = 0; i < m_nodes.size(); ++i) {
            if (m_nodes.at(i).type == QLatin1String(menulayout::kTypeSubmenu)
                && m_nodes.at(i).id == targetId) {
                targetIdx = i;
                break;
            }
        }
        if (targetIdx < 0)
            return;
    }
    QList<menulayout::Node> *list = nullptr;
    int index = -1;
    if (m_tree->currentItem() != nullptr)
        m_selectionPath = currentIndexPath();
    if (!locate(m_selectionPath, &list, &index))
        return;
    if (toRoot && m_selectionPath.size() == 1)
        return;  // 已经在根菜单
    const menulayout::Node node = list->at(index);
    if (!toRoot && node.type == QLatin1String(menulayout::kTypeSubmenu))
        return;  // 子菜单不能再移进子菜单（旧版同口径）
    const QList<int> oldPath = m_selectionPath;
    list->removeAt(index);
    if (oldPath.size() == 1 && index < targetIdx)
        --targetIdx;  // 从根列表移除后，后面的顶层子菜单下标左移一位
    if (toRoot) {
        m_nodes.append(node);
        m_selectionPath = {static_cast<int>(m_nodes.size()) - 1};
    } else {
        m_nodes[targetIdx].children.append(node);
        m_selectionPath = {targetIdx,
                           static_cast<int>(m_nodes.at(targetIdx).children.size()) - 1};
    }
    // 旧父级子菜单被搬空 → 移除（旧版 _remove_empty_submenu）
    if (oldPath.size() == 2) {
        const int parentIdx = oldPath.first();
        if (parentIdx >= 0 && parentIdx < m_nodes.size()
            && m_nodes.at(parentIdx).type == QLatin1String(menulayout::kTypeSubmenu)
            && m_nodes.at(parentIdx).children.isEmpty()) {
            m_nodes.removeAt(parentIdx);
            if (parentIdx < m_selectionPath.first())
                m_selectionPath.first() -= 1;
        }
    }
    afterChange();
}

void MenuLayoutEditor::toggleSelectedVisible()
{
    QList<menulayout::Node> *list = nullptr;
    int index = -1;
    if (!locate(m_selectionPath, &list, &index))
        return;
    (*list)[index].visible = !(*list)[index].visible;
    afterChange();
}

void MenuLayoutEditor::renameSelected()
{
    QList<menulayout::Node> *list = nullptr;
    int index = -1;
    if (!locate(m_selectionPath, &list, &index))
        return;
    menulayout::Node &node = (*list)[index];
    if (node.type == QLatin1String(menulayout::kTypeSeparator))
        return;
    const QString current = node.alias.isEmpty()
                                ? (node.type == QLatin1String(menulayout::kTypeSubmenu)
                                       ? node.label
                                       : menulayout::defaultLabel(node.id))
                                : node.alias;
    bool ok = false;
    const QString text = QInputDialog::getText(
        this, QStringLiteral("菜单项名称"),
        QStringLiteral("输入显示名称（留空恢复默认名）："), QLineEdit::Normal, current, &ok);
    if (!ok)
        return;
    const QString cleaned = text.trimmed().left(40);
    const QString defaultName = node.type == QLatin1String(menulayout::kTypeSubmenu)
                                    ? node.label
                                    : menulayout::defaultLabel(node.id);
    node.alias = (cleaned.isEmpty() || cleaned == defaultName) ? QString() : cleaned;
    afterChange();
}

void MenuLayoutEditor::insertSeparator()
{
    menulayout::Node separator;
    separator.type = QString::fromLatin1(menulayout::kTypeSeparator);
    separator.id = nextSeparatorId();
    QList<menulayout::Node> *list = nullptr;
    int index = -1;
    if (locate(m_selectionPath, &list, &index)) {
        list->insert(index + 1, separator);
        m_selectionPath.last() = index + 1;
    } else {
        m_nodes.append(separator);
        m_selectionPath = {static_cast<int>(m_nodes.size()) - 1};
    }
    afterChange();
}

void MenuLayoutEditor::createSubmenu()
{
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, QStringLiteral("新建子菜单"), QStringLiteral("子菜单名称："), QLineEdit::Normal,
        QStringLiteral("新子菜单"), &ok);
    if (!ok)
        return;
    const QString cleaned = name.trimmed().left(40);
    if (cleaned.isEmpty())
        return;
    menulayout::Node submenu;
    submenu.type = QString::fromLatin1(menulayout::kTypeSubmenu);
    QSet<QString> ids;
    collectNodeIds(m_nodes, ids);
    int counter = 1;
    while (ids.contains(QStringLiteral("user.submenu-%1").arg(counter)))
        ++counter;
    submenu.id = QStringLiteral("user.submenu-%1").arg(counter);
    submenu.label = cleaned;
    int insertAt = m_nodes.size();
    if (m_selectionPath.size() == 1)
        insertAt = m_selectionPath.first() + 1;
    m_nodes.insert(insertAt, submenu);
    m_selectionPath = {insertAt};
    afterChange();
}

void MenuLayoutEditor::deleteSelected()
{
    QList<menulayout::Node> *list = nullptr;
    int index = -1;
    if (!locate(m_selectionPath, &list, &index))
        return;
    const menulayout::Node &node = (*list)[index];
    if (node.type == QLatin1String(menulayout::kTypeAction))
        return;  // 动作只能隐藏，不能删
    if (node.type == QLatin1String(menulayout::kTypeSubmenu)
        && !node.children.isEmpty()) {
        const QString name = node.alias.isEmpty() ? node.label : node.alias;
        const auto answer = QMessageBox::question(
            this, QStringLiteral("删除子菜单"),
            QStringLiteral("删除子菜单「%1」及其中的 %2 项？").arg(name).arg(node.children.size()));
        if (answer != QMessageBox::Yes)
            return;
    }
    list->removeAt(index);
    if (list->isEmpty()) {
        m_selectionPath.clear();
    } else if (index >= list->size()) {
        m_selectionPath.last() = list->size() - 1;
    } else {
        m_selectionPath.last() = index;
    }
    afterChange();
}

}  // namespace pet
