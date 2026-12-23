#include "ui/MenuLayoutEditor.h"

#include <QBrush>
#include <QGridLayout>
#include <QColor>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QSplitter>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <functional>

namespace pet {

namespace {

QJsonObject dataOf(const menulayout::Node &node)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("type"), node.type);
    obj.insert(QStringLiteral("id"), node.id);
    obj.insert(QStringLiteral("label"), node.label);
    obj.insert(QStringLiteral("visible"), node.visible);
    obj.insert(QStringLiteral("alias"), node.alias);
    obj.insert(QStringLiteral("section"), node.section);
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
    return node;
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
    m_toggle = makeButton(QStringLiteral("显示/隐藏"),
                          QStringLiteral("切换选中项是否出现在右键菜单里"));
    m_rename = makeButton(QStringLiteral("改名…"),
                          QStringLiteral("给选中项换个别名（留空恢复默认名）"));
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

    m_hint = new QLabel(QStringLiteral("拖拽菜单项调整顺序；把菜单项拖到子菜单上即可移入。"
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
    m_tree->setHeaderLabels({QStringLiteral("菜单项"), QStringLiteral("状态")});
    m_tree->setColumnWidth(0, 230);
    m_tree->setColumnWidth(1, 56);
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

QTreeWidgetItem *MenuLayoutEditor::addItem(QTreeWidgetItem *parent, const menulayout::Node &node)
{
    auto *item = new QTreeWidgetItem();
    item->setText(0, displayNameOf(node));
    item->setData(0, Qt::UserRole, dataOf(node));
    item->setText(1, node.visible ? QStringLiteral("显示") : QStringLiteral("隐藏"));
    if (!node.visible)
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
        addItem(item, child);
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
    const QJsonObject data =
        item != nullptr ? item->data(0, Qt::UserRole).toJsonObject() : QJsonObject();
    const QString type = data.value(QStringLiteral("type")).toString();
    const bool has = item != nullptr;
    const bool isAction = type == QLatin1String(menulayout::kTypeAction);
    const bool isSubmenu = type == QLatin1String(menulayout::kTypeSubmenu);
    const bool isSeparator = type == QLatin1String(menulayout::kTypeSeparator);
    m_up->setEnabled(has);
    m_down->setEnabled(has);
    m_toggle->setEnabled(has);
    m_rename->setEnabled(isAction || isSubmenu);
    m_delete->setEnabled(isSubmenu || isSeparator);
    m_separator->setEnabled(true);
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
