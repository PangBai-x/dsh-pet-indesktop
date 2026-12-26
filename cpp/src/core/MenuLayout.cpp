#include "core/MenuLayout.h"

#include <QJsonValue>
#include <QSet>

#include <functional>

namespace pet::menulayout {

namespace {

Node makeAction(const QString &id)
{
    Node node;
    node.type = QString::fromLatin1(kTypeAction);
    node.id = id;
    return node;
}

Node makeSeparator(const QString &id)
{
    Node node;
    node.type = QString::fromLatin1(kTypeSeparator);
    node.id = id;
    return node;
}

Node makeSubmenu(const QString &id, const QString &label, const QList<Node> &children)
{
    Node node;
    node.type = QString::fromLatin1(kTypeSubmenu);
    node.id = id;
    node.label = label;
    node.children = children;
    return node;
}

/// 旧版 ACTION_LABELS 中 C++ 已实现的动作（标签逐字对齐旧版）。
///
/// 默认图标取旧版**各建造器**实际画的那一枚（`add_action` / `add_submenu` 的
/// icon 参数）。旧版另有一张 `ACTION_ICONS` 注册表，与建造器在三处不一致
/// （`quit` 建造器画叉、注册表写 `quit` 落到兜底圆圈；`agent_link` /
/// `proactive_screen` 建造器不画、注册表画）——用户平时看到的是建造器那张，
/// C++ 只留这一张，「回默认图标」也回到它。
const QList<ActionInfo> &registryStorage()
{
    static const QList<ActionInfo> kActions = {
        {QStringLiteral("ojingjing"), QStringLiteral("厉害了我的鲸"), false, QString()},
        {QStringLiteral("chat"), QStringLiteral("AI 对话"), false, QStringLiteral("chat")},
        {QStringLiteral("look_screen"), QStringLiteral("看看屏幕"), false,
         QStringLiteral("screen")},
        {QStringLiteral("screen_capture"), QStringLiteral("截图提问"), false,
         QStringLiteral("size")},
        {QStringLiteral("animations_hub"), QStringLiteral("播放动画"), false,
         QStringLiteral("play")},
        {QStringLiteral("character"), QStringLiteral("切换角色"), false,
         QStringLiteral("character")},
        {QStringLiteral("playback_speed"), QStringLiteral("播放速率"), false,
         QStringLiteral("speed")},
        {QStringLiteral("size"), QStringLiteral("大小"), false, QStringLiteral("size")},
        {QStringLiteral("drag_physics"), QStringLiteral("拖动物理"), true,
         QStringLiteral("physics")},
        {QStringLiteral("no_move"), QStringLiteral("不移动"), true,
         QStringLiteral("pause")},
        {QStringLiteral("on_top"), QStringLiteral("窗口置顶"), true, QStringLiteral("pin")},
        {QStringLiteral("autostart"), QStringLiteral("开机自启"), true,
         QStringLiteral("autostart")},
        {QStringLiteral("return_corner"), QStringLiteral("回到右下角"), false,
         QStringLiteral("corner")},
        {QStringLiteral("hide_pet"), QStringLiteral("隐藏桌宠"), false,
         QStringLiteral("hide")},
        {QStringLiteral("edge_probe"), QStringLiteral("边缘探头"), true,
         QStringLiteral("corner")},
        {QStringLiteral("deepseek_web"), QStringLiteral("打开网页版 DeepSeek"), false,
         QStringLiteral("web")},
        {QStringLiteral("check_update"), QStringLiteral("检查更新"), false,
         QStringLiteral("update")},
        {QStringLiteral("github_project"), QStringLiteral("GitHub 项目页"), false,
         QStringLiteral("web")},
        {QStringLiteral("voice_chime_now"), QStringLiteral("立即报时"), false,
         QStringLiteral("chat")},
        {QStringLiteral("voice_chime_toggle"), QStringLiteral("语音报时"), true,
         QStringLiteral("chat")},
        {QStringLiteral("festival_now"), QStringLiteral("今日节日"), false,
         QStringLiteral("todo")},
        {QStringLiteral("festival_toggle"), QStringLiteral("节日提醒"), true,
         QStringLiteral("todo")},
        {QStringLiteral("divination_draw"), QStringLiteral("抽支签"), false,
         QStringLiteral("todo")},
        {QStringLiteral("weather"), QStringLiteral("查看天气"), false,
         QStringLiteral("weather")},
        {QStringLiteral("weather_cities"), QStringLiteral("天气城市"), false,
         QStringLiteral("weather")},
        {QStringLiteral("network_info"), QStringLiteral("网络信息"), false,
         QStringLiteral("web")},
        {QStringLiteral("agent_link"), QStringLiteral("Agent 联动"), false, QString()},
        {QStringLiteral("proactive_screen"), QStringLiteral("主动识屏"), false, QString()},
        {QStringLiteral("todo_panel"), QStringLiteral("待办提醒"), false,
         QStringLiteral("todo")},
        {QStringLiteral("quiet_mode"), QStringLiteral("免打扰"), false,
         QStringLiteral("pause")},
        {QStringLiteral("memory_trim"), QStringLiteral("回收内存"), false,
         QStringLiteral("clear")},
        {QStringLiteral("modern_settings"), QStringLiteral("桌宠设置"), false,
         QStringLiteral("settings")},
        {QStringLiteral("quit"), QStringLiteral("退出"), false, QStringLiteral("exit")},
    };
    return kActions;
}

/// 旧版 `_MENU_LAYOUT_DROPPED_ACTIONS`：已退役动作（多宠时代的鼠标穿透）。
bool isDroppedAction(const QString &id)
{
    return id == QLatin1String("mouse_through");
}

QString cleanAlias(const QJsonValue &value)
{
    return value.toString().trimmed().left(40);
}

QString cleanNodeId(const QJsonValue &value)
{
    return value.toString().trimmed().left(64);
}

Node nodeFromObject(const QJsonObject &obj)
{
    Node node;
    node.type = obj.value(QStringLiteral("type")).toString().trimmed();
    node.id = cleanNodeId(obj.value(QStringLiteral("id")));
    node.label = obj.value(QStringLiteral("label")).toString().trimmed().left(80);
    node.visible = obj.value(QStringLiteral("visible")).toBool(true);
    node.section = obj.value(QStringLiteral("section")).toString().trimmed().left(40);
    node.alias = cleanAlias(obj.value(QStringLiteral("alias")));
    if (obj.contains(QStringLiteral("icon"))) {
        node.hasIcon = true;
        node.icon = iconFromJson(obj.value(QStringLiteral("icon")));
    }
    if (obj.value(QStringLiteral("children")).isArray())
        node.children = nodesFromJson(obj.value(QStringLiteral("children")).toArray());
    return node;
}

/// 丢掉退役动作（递归，就地）。
QList<Node> dropRemovedActions(const QList<Node> &nodes)
{
    QList<Node> kept;
    for (Node node : nodes) {
        if (node.type == QLatin1String(kTypeAction) && isDroppedAction(node.id))
            continue;
        if (!node.children.isEmpty())
            node.children = dropRemovedActions(node.children);
        kept.append(node);
    }
    return kept;
}

/// 类旧版 `_insert_at_template_anchor`：插到最近的模板同胞旁边，不打乱用户节点顺序。
void insertAtTemplateAnchor(QList<Node> &target, const Node &node, const QList<Node> &templ,
                            int templateIndex)
{
    for (int i = templateIndex - 1; i >= 0; --i) {
        const QString siblingId = templ.at(i).id;
        for (int j = 0; j < target.size(); ++j) {
            if (target.at(j).id == siblingId) {
                target.insert(j + 1, node);
                return;
            }
        }
    }
    for (int i = templateIndex + 1; i < templ.size(); ++i) {
        const QString siblingId = templ.at(i).id;
        for (int j = 0; j < target.size(); ++j) {
            if (target.at(j).id == siblingId) {
                target.insert(j, node);
                return;
            }
        }
    }
    target.append(node);
}

void collectActionIds(const QList<Node> &nodes, QSet<QString> &out)
{
    for (const Node &node : nodes) {
        if (node.type == QLatin1String(kTypeAction))
            out.insert(node.id);
        collectActionIds(node.children, out);
    }
}

/// 类旧版 `_merge_future_default_actions`：把「保存覆写之后才新增的默认动作」补进来。
void mergeFutureDefaultActions(QList<Node> &target, const QList<Node> &templ,
                               const QSet<QString> &registered, QSet<QString> &present,
                               QStringList &normalization)
{
    static const QSet<QString> kRequired = {QStringLiteral("modern_settings"),
                                            QStringLiteral("quit")};
    for (int index = 0; index < templ.size(); ++index) {
        const Node &defaultNode = templ.at(index);
        if (defaultNode.type == QLatin1String(kTypeAction)) {
            if (present.contains(defaultNode.id) || !registered.contains(defaultNode.id)
                || kRequired.contains(defaultNode.id))
                continue;
            insertAtTemplateAnchor(target, defaultNode, templ, index);
            present.insert(defaultNode.id);
            normalization.append(QStringLiteral("default-action-added:") + defaultNode.id);
            continue;
        }
        if (defaultNode.type != QLatin1String(kTypeSubmenu))
            continue;
        int matching = -1;
        for (int i = 0; i < target.size(); ++i) {
            if (target.at(i).type == QLatin1String(kTypeSubmenu)
                && target.at(i).id == defaultNode.id) {
                matching = i;
                break;
            }
        }
        if (matching >= 0) {
            mergeFutureDefaultActions(target[matching].children, defaultNode.children,
                                      registered, present, normalization);
            continue;
        }
        QList<Node> missingChildren;
        mergeFutureDefaultActions(missingChildren, defaultNode.children, registered, present,
                                  normalization);
        if (!missingChildren.isEmpty()) {
            Node submenu = defaultNode;
            submenu.children = missingChildren;
            insertAtTemplateAnchor(target, submenu, templ, index);
        }
    }
}

QList<Node> normalizeSeparators(const QList<Node> &nodes)
{
    QList<Node> normalized;
    for (const Node &node : nodes) {
        if (node.type == QLatin1String(kTypeSeparator)) {
            if (normalized.isEmpty()
                || normalized.last().type == QLatin1String(kTypeSeparator))
                continue;
        }
        normalized.append(node);
    }
    while (!normalized.isEmpty()
           && normalized.last().type == QLatin1String(kTypeSeparator))
        normalized.removeLast();
    return normalized;
}

bool containsAction(const QList<Node> &nodes, const QString &actionId)
{
    for (const Node &node : nodes) {
        if (node.type == QLatin1String(kTypeAction) && node.id == actionId)
            return true;
        if (containsAction(node.children, actionId))
            return true;
    }
    return false;
}

QList<Node> safeFallbackNodes()
{
    QList<Node> nodes;
    for (const QString &id : {QStringLiteral("modern_settings"), QStringLiteral("quit")})
        nodes.append(makeAction(id));
    return nodes;
}

}  // namespace

const QList<ActionInfo> &registeredActions()
{
    return registryStorage();
}

QSet<QString> registeredIds()
{
    QSet<QString> ids;
    for (const ActionInfo &info : registryStorage())
        ids.insert(info.id);
    return ids;
}

QString defaultLabel(const QString &actionId)
{
    for (const ActionInfo &info : registryStorage()) {
        if (info.id == actionId)
            return info.label;
    }
    return actionId;
}

QString defaultIconName(const QString &actionId)
{
    for (const ActionInfo &info : registryStorage()) {
        if (info.id == actionId)
            return info.icon;
    }
    return QString();
}

const QList<IconChoice> &builtinIconChoices()
{
    static const QList<IconChoice> kChoices = {
        {QStringLiteral("默认图标"), QStringLiteral("default")},
        {QStringLiteral("无图标"), QStringLiteral("none")},
        {QStringLiteral("对话"), QStringLiteral("chat")},
        {QStringLiteral("屏幕"), QStringLiteral("screen")},
        {QStringLiteral("播放"), QStringLiteral("play")},
        {QStringLiteral("角色"), QStringLiteral("character")},
        {QStringLiteral("速度"), QStringLiteral("speed")},
        {QStringLiteral("尺寸"), QStringLiteral("size")},
        {QStringLiteral("桌宠"), QStringLiteral("pet")},
        {QStringLiteral("交互"), QStringLiteral("interaction")},
        {QStringLiteral("置顶"), QStringLiteral("pin")},
        {QStringLiteral("隐藏"), QStringLiteral("hide")},
        {QStringLiteral("应用"), QStringLiteral("application")},
        {QStringLiteral("清除"), QStringLiteral("clear")},
        {QStringLiteral("网页"), QStringLiteral("web")},
        {QStringLiteral("下载"), QStringLiteral("download")},
        {QStringLiteral("更新"), QStringLiteral("update")},
        {QStringLiteral("自动化"), QStringLiteral("automation")},
        {QStringLiteral("设置"), QStringLiteral("settings")},
        {QStringLiteral("待办"), QStringLiteral("todo")},
    };
    return kChoices;
}

IconOverride iconFromJson(const QJsonValue &value)
{
    IconOverride icon;
    if (value.isObject()) {
        const QJsonObject obj = value.toObject();
        if (obj.value(QStringLiteral("kind")).toString() == QLatin1String("file")) {
            icon.kind = IconOverride::Kind::File;
            icon.path = obj.value(QStringLiteral("path")).toString().left(2048);
            if (obj.value(QStringLiteral("display")).toString() == QLatin1String("cover"))
                icon.display = QStringLiteral("cover");
            return icon;
        }
        // 形状不对的对象：旧版把整个 dict 当字符串落进图标名 → 未知名 → 兜底圆圈。
        icon.kind = IconOverride::Kind::Builtin;
        return icon;
    }
    if (value.isString()) {
        const QString name = value.toString().left(40);
        if (name == QLatin1String("default"))
            return icon;
        if (name != QLatin1String("none") && !name.isEmpty()) {
            icon.kind = IconOverride::Kind::Builtin;
            icon.name = name;
            return icon;
        }
    }
    // "none" / 空串 / null / 其它类型的值 = 不显示图标（旧版 str(icon or "none")）。
    icon.kind = IconOverride::Kind::None;
    return icon;
}

QJsonValue iconToJson(const IconOverride &icon)
{
    switch (icon.kind) {
    case IconOverride::Kind::Default:
        return QJsonValue(QStringLiteral("default"));
    case IconOverride::Kind::None:
        return QJsonValue(QStringLiteral("none"));
    case IconOverride::Kind::Builtin:
        return QJsonValue(icon.name);
    case IconOverride::Kind::File:
        break;
    }
    QJsonObject obj;
    obj.insert(QStringLiteral("kind"), QStringLiteral("file"));
    obj.insert(QStringLiteral("path"), icon.path.left(2048));
    obj.insert(QStringLiteral("display"), icon.display == QLatin1String("cover")
                                             ? QStringLiteral("cover")
                                             : QStringLiteral("contain"));
    return obj;
}

QJsonObject defaultLayout()
{
    const QJsonObject obj = toOverrideLayout(defaultNodes());
    QJsonObject out = obj;
    out.insert(QStringLiteral("layout_id"), QStringLiteral("modern-default-v1"));
    return out;
}

QList<Node> defaultNodes()
{
    // 与旧版 pet/menu_templates/modern-default-v1.json 逐项对齐（顺序 / 可见性 /
    // 分段；4.4.197，B9）：语音报时与节日提醒的四个动作默认隐藏（用户可在菜单
    // 编排里重新显示），工具区直接跟在「工具与帮助」子菜单后面。
    auto sectioned = [](Node node, const QString &section) {
        node.section = section;
        return node;
    };
    auto hiddenAction = [&sectioned](const QString &id, const QString &section) {
        Node node = makeAction(id);
        node.visible = false;
        return sectioned(node, section);
    };
    QList<Node> nodes;
    nodes.append(sectioned(makeAction(QStringLiteral("ojingjing")), QStringLiteral("profile")));
    nodes.append(makeSeparator(QStringLiteral("default.separator-profile")));
    nodes.append(sectioned(makeAction(QStringLiteral("chat")), QStringLiteral("interaction")));
    nodes.append(
        sectioned(makeAction(QStringLiteral("look_screen")), QStringLiteral("interaction")));
    nodes.append(
        sectioned(makeAction(QStringLiteral("screen_capture")), QStringLiteral("interaction")));
    nodes.append(makeSeparator(QStringLiteral("default.separator-interaction")));
    nodes.append(
        sectioned(makeAction(QStringLiteral("animations_hub")), QStringLiteral("playback")));
    nodes.append(sectioned(makeAction(QStringLiteral("character")), QStringLiteral("playback")));
    nodes.append(
        sectioned(makeAction(QStringLiteral("playback_speed")), QStringLiteral("playback")));
    nodes.append(sectioned(makeAction(QStringLiteral("size")), QStringLiteral("playback")));
    nodes.append(makeSeparator(QStringLiteral("default.separator-playback")));
    nodes.append(sectioned(
        makeSubmenu(
            QStringLiteral("pet_controls"), QStringLiteral("桌宠控制"),
            {makeAction(QStringLiteral("drag_physics")), makeAction(QStringLiteral("no_move")),
             makeAction(QStringLiteral("on_top")), makeAction(QStringLiteral("autostart")),
             makeAction(QStringLiteral("return_corner")), makeAction(QStringLiteral("hide_pet")),
             makeAction(QStringLiteral("edge_probe"))}),
        QStringLiteral("pet")));
    nodes.append(makeSeparator(QStringLiteral("default.separator-pet")));
    nodes.append(sectioned(
        makeSubmenu(
            QStringLiteral("tools_help"), QStringLiteral("工具与帮助"),
            {makeAction(QStringLiteral("deepseek_web")),
             makeAction(QStringLiteral("check_update")),
             makeAction(QStringLiteral("network_info")),
             makeAction(QStringLiteral("github_project"))}),
        QStringLiteral("tools")));
    nodes.append(sectioned(makeAction(QStringLiteral("agent_link")), QStringLiteral("tools")));
    nodes.append(
        sectioned(makeAction(QStringLiteral("proactive_screen")), QStringLiteral("tools")));
    nodes.append(sectioned(makeAction(QStringLiteral("todo_panel")), QStringLiteral("tools")));
    nodes.append(sectioned(makeAction(QStringLiteral("quiet_mode")), QStringLiteral("tools")));
    nodes.append(sectioned(makeAction(QStringLiteral("memory_trim")), QStringLiteral("tools")));
    nodes.append(sectioned(makeAction(QStringLiteral("weather")), QStringLiteral("tools")));
    nodes.append(
        sectioned(makeAction(QStringLiteral("weather_cities")), QStringLiteral("tools")));
    nodes.append(hiddenAction(QStringLiteral("voice_chime_now"), QStringLiteral("tools")));
    nodes.append(hiddenAction(QStringLiteral("voice_chime_toggle"), QStringLiteral("tools")));
    nodes.append(hiddenAction(QStringLiteral("festival_now"), QStringLiteral("tools")));
    nodes.append(hiddenAction(QStringLiteral("festival_toggle"), QStringLiteral("tools")));
    nodes.append(
        sectioned(makeAction(QStringLiteral("divination_draw")), QStringLiteral("tools")));
    nodes.append(makeSeparator(QStringLiteral("default.separator-tools")));
    nodes.append(
        sectioned(makeAction(QStringLiteral("modern_settings")), QStringLiteral("system")));
    nodes.append(sectioned(makeAction(QStringLiteral("quit")), QStringLiteral("system")));
    return nodes;
}

QJsonObject nodeToJson(const Node &node)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("type"), node.type);
    if (!node.id.isEmpty())
        obj.insert(QStringLiteral("id"), node.id);
    obj.insert(QStringLiteral("visible"), node.visible);
    if (node.type == QLatin1String(kTypeSubmenu)) {
        obj.insert(QStringLiteral("label"), node.label);
        QJsonArray children;
        for (const Node &child : node.children)
            children.append(nodeToJson(child));
        obj.insert(QStringLiteral("children"), children);
    }
    if (!node.section.isEmpty())
        obj.insert(QStringLiteral("section"), node.section);
    if (!node.alias.isEmpty())
        obj.insert(QStringLiteral("alias"), node.alias);
    if (node.hasIcon)
        obj.insert(QStringLiteral("icon"), iconToJson(node.icon));
    return obj;
}

QList<Node> nodesFromJson(const QJsonArray &array)
{
    QList<Node> nodes;
    for (const QJsonValue &value : array) {
        if (!value.isObject())
            continue;
        const Node node = nodeFromObject(value.toObject());
        if (node.type == QLatin1String(kTypeAction)
            || node.type == QLatin1String(kTypeSeparator)
            || node.type == QLatin1String(kTypeSubmenu)) {
            nodes.append(node);
        }
    }
    return nodes;
}

QJsonObject toOverrideLayout(const QList<Node> &nodes)
{
    QJsonObject layout;
    layout.insert(QStringLiteral("schema_version"), 1);
    layout.insert(QStringLiteral("layout_id"), QStringLiteral("user"));
    QJsonArray array;
    for (const Node &node : nodes)
        array.append(nodeToJson(node));
    layout.insert(QStringLiteral("nodes"), array);
    return layout;
}

QList<Node> parseNodes(const QJsonObject &layout)
{
    if (!layout.value(QStringLiteral("nodes")).isArray())
        return {};
    return nodesFromJson(layout.value(QStringLiteral("nodes")).toArray());
}

QJsonObject sanitizeOverride(const QJsonObject &raw)
{
    if (raw.isEmpty() || !raw.value(QStringLiteral("nodes")).isArray())
        return {};
    QList<Node> nodes = dropRemovedActions(nodesFromJson(raw.value(QStringLiteral("nodes")).toArray()));
    if (nodes.isEmpty())
        return {};
    return toOverrideLayout(nodes);
}

bool nodesEqual(const QList<Node> &a, const QList<Node> &b)
{
    if (a.size() != b.size())
        return false;
    for (int i = 0; i < a.size(); ++i) {
        const Node &left = a.at(i);
        const Node &right = b.at(i);
        if (left.type != right.type || left.id != right.id || left.visible != right.visible
            || left.alias != right.alias || left.hasIcon != right.hasIcon
            || left.icon != right.icon)
            return false;
        if (left.type == QLatin1String(kTypeSubmenu) && left.label != right.label)
            return false;
        if (!nodesEqual(left.children, right.children))
            return false;
    }
    return true;
}

QJsonObject materializeImplicitSeparators(const QJsonObject &rawLayout)
{
    QList<Node> nodes = parseNodes(rawLayout);
    if (nodes.isEmpty())
        return rawLayout;

    // 收集已用 id（分隔线命名不撞车）。
    QSet<QString> usedIds;
    std::function<void(const QList<Node> &)> collect = [&](const QList<Node> &list) {
        for (const Node &node : list) {
            usedIds.insert(node.id);
            collect(node.children);
        }
    };
    collect(nodes);
    int counter = 1;
    auto nextId = [&]() {
        while (usedIds.contains(QStringLiteral("user.separator-%1").arg(counter)))
            ++counter;
        const QString id = QStringLiteral("user.separator-%1").arg(counter);
        usedIds.insert(id);
        ++counter;
        return id;
    };

    std::function<QList<Node>(const QList<Node> &)> upgrade = [&](const QList<Node> &list) {
        QList<Node> upgraded;
        for (const Node &node : list) {
            Node copy = node;
            if (copy.type == QLatin1String(kTypeSubmenu))
                copy.children = upgrade(copy.children);
            upgraded.append(copy);
        }
        for (const Node &node : upgraded) {
            if (node.type == QLatin1String(kTypeSeparator))
                return upgraded;  // 已有显式分割线：不动
        }
        QList<Node> out;
        QString previousSection;
        for (const Node &node : upgraded) {
            const QString section = node.section;
            if (!out.isEmpty() && !section.isEmpty() && !previousSection.isEmpty()
                && section != previousSection) {
                out.append(makeSeparator(nextId()));
            }
            out.append(node);
            if (!section.isEmpty())
                previousSection = section;
        }
        return out;
    };

    QJsonObject layout = rawLayout;
    QJsonArray array;
    for (const Node &node : upgrade(nodes))
        array.append(nodeToJson(node));
    layout.insert(QStringLiteral("nodes"), array);
    return layout;
}

QList<Node> editableNodes(const QJsonObject &rawOverride)
{
    if (rawOverride.isEmpty() || !rawOverride.value(QStringLiteral("nodes")).isArray())
        return defaultNodes();
    QList<Node> nodes = parseNodes(sanitizeOverride(rawOverride));
    if (nodes.isEmpty())
        return defaultNodes();
    nodes = dropRemovedActions(nodes);
    // 用户覆写缺少的新默认动作先补齐（对齐旧版编辑器 set_layout 口径），
    // 之后再物化隐式分段（等价于 legacy set_layout 里 merge → materialize 的顺序）。
    QSet<QString> present;
    collectActionIds(nodes, present);
    const QSet<QString> registered = registeredIds();
    QStringList ignored;
    mergeFutureDefaultActions(nodes, defaultNodes(), registered, present, ignored);
    const QJsonObject upgraded = materializeImplicitSeparators(toOverrideLayout(nodes));
    return parseNodes(upgraded);
}

Resolved resolve(const QJsonObject &rawOverride, const QSet<QString> &available)
{
    Resolved result;
    const QSet<QString> registered = registeredIds();

    bool isUser = !rawOverride.isEmpty() && rawOverride.value(QStringLiteral("nodes")).isArray();
    QList<Node> nodes;
    QString source;
    if (!isUser) {
        nodes = defaultNodes();
        source = QStringLiteral("default");
    } else {
        source = QStringLiteral("user");
        // 校验顺序对齐旧版：先看 schema 版本（未清洗前的原始值），再清洗、
        // 查重复动作 / 子菜单深度。
        if (rawOverride.value(QStringLiteral("schema_version")).toInt() != 1) {
            result.diagnostics.append(
                QStringLiteral("unsupported-schema:%1")
                    .arg(rawOverride.value(QStringLiteral("schema_version")).toInt()));
            result.nodes = safeFallbackNodes();
            result.source = QStringLiteral("fallback");
            return result;
        }
        const QJsonObject layout = sanitizeOverride(rawOverride);
        if (layout.isEmpty()) {
            result.nodes = defaultNodes();
            result.source = QStringLiteral("default");
            return result;
        }
        nodes = parseNodes(layout);
        QSet<QString> seen;
        std::function<void(const QList<Node> &, int)> visit = [&](const QList<Node> &list,
                                                                  int depth) {
            for (const Node &node : list) {
                if (node.type == QLatin1String(kTypeAction)) {
                    if (seen.contains(node.id))
                        result.diagnostics.append(
                            QStringLiteral("duplicate-action:") + node.id);
                    seen.insert(node.id);
                }
                if (node.type == QLatin1String(kTypeSubmenu)) {
                    if (depth >= 1)
                        result.diagnostics.append(
                            QStringLiteral("submenu-depth-exceeded:") + node.id);
                    visit(node.children, depth + 1);
                }
            }
        };
        visit(nodes, 0);
        if (!result.diagnostics.isEmpty()) {
            result.nodes = safeFallbackNodes();
            result.source = QStringLiteral("fallback");
            return result;
        }
        // 物化隐式分段 + 合并「保存覆写之后新增的默认动作」
        nodes = parseNodes(materializeImplicitSeparators(toOverrideLayout(nodes)));
        QSet<QString> present;
        collectActionIds(nodes, present);
        mergeFutureDefaultActions(nodes, defaultNodes(), registered, present,
                                  result.normalization);
    }

    // 按可用集过滤 + 规范化
    std::function<QList<Node>(const QList<Node> &)> filter = [&](const QList<Node> &list) {
        QList<Node> out;
        for (const Node &node : list) {
            if (!node.visible)
                continue;
            if (node.type == QLatin1String(kTypeSeparator)) {
                out.append(node);
                continue;
            }
            if (node.type == QLatin1String(kTypeAction)) {
                if (!registered.contains(node.id)) {
                    result.normalization.append(QStringLiteral("unknown-action:") + node.id);
                    continue;
                }
                if (!available.contains(node.id))
                    continue;
                out.append(node);
                continue;
            }
            if (node.type == QLatin1String(kTypeSubmenu)) {
                Node copy = node;
                copy.children = normalizeSeparators(filter(node.children));
                if (!copy.children.isEmpty())
                    out.append(copy);
                continue;
            }
        }
        return normalizeSeparators(out);
    };
    QList<Node> resolved = filter(nodes);

    for (const QString &required : {QStringLiteral("modern_settings"), QStringLiteral("quit")}) {
        if (registered.contains(required) && available.contains(required)
            && !containsAction(resolved, required)) {
            resolved.append(makeAction(required));
            result.normalization.append(QStringLiteral("required-action-restored:") + required);
        }
    }

    result.nodes = resolved;
    result.source = result.normalization.isEmpty() ? source : QStringLiteral("normalized");
    return result;
}

}  // namespace pet::menulayout
