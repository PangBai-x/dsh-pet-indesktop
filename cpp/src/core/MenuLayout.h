#pragma once

/// 右键菜单版本化布局域（M4-T21，移植自旧版 `pet/menu_layout.py`）。
///
/// 布局是一棵最多一层子菜单的节点树：
/// - `action`：动作 id（见 `registeredActions()`），`visible=false` 表示隐藏
///   （编辑器的「删除」语义 = 隐藏），`alias` 是用户改的名字；
/// - `separator`：显式分割线节点（旧版 `section` 隐式分段由
///   `materializeImplicitSeparators` 升级成显式节点）；
/// - `submenu`：一层子菜单，`label` 是默认标题、`alias` 覆盖它；
/// - 动作 / 子菜单节点可带图标覆写 `icon`（`IconOverride`，M4-T86）。
///
/// 解析契约（对齐旧版 `resolve_menu_layout`）：
/// - 覆写为空（没有节点）→ 用内置默认 `modern-default-v1`；
/// - schema 不对 / 动作重复 / 子菜单嵌套超一层 → 回退到安全集
///   （只有「桌宠设置 + 退出」），带诊断；
/// - 用户覆写里的「新默认动作」在旧覆写里缺席 = 该覆写早于这个动作 → 自动
///   按模板锚点补进来（`mergeDefaultMenuActions`）；
/// - 运行时再按可用集过滤（不可用/未知动作跳过），规范化首尾/连续分割线；
/// - `modern_settings` / `quit` 必需（被藏或被删时恢复）。
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace pet::menulayout {

/// 节点类型常量（避免拼写漂移）。
inline constexpr const char *kTypeAction = "action";
inline constexpr const char *kTypeSeparator = "separator";
inline constexpr const char *kTypeSubmenu = "submenu";

/// 节点图标覆写（M4-T86，旧版节点 `icon` 字段）。
///
/// - 节点没写 `icon`（`Node::hasIcon == false`）= 动作默认图标
///   （`defaultIconName()`；子菜单与部分动作默认没有图标）；
/// - `None` = 不显示图标；
/// - `Builtin` = 内置图标名（候选见 `builtinIconChoices()`，未知名画兜底圆圈）；
/// - `File` = 本地图片（≤ 5 MB；`contain` 完整显示 / `cover` 裁切填满），
///   文件失效时回落到默认图标。
struct IconOverride {
    enum class Kind { Default, None, Builtin, File };
    Kind kind = Kind::Default;
    QString name;     ///< Builtin：内置图标名
    QString path;     ///< File：本地图片路径
    QString display = QStringLiteral("contain");  ///< File：contain / cover
    bool operator==(const IconOverride &) const = default;
};

struct IconChoice {
    QString label;
    QString name;
};

struct Node {
    QString type;  ///< "action" / "separator" / "submenu"
    QString id;    ///< action id 或自定义节点 id（分隔线 user.separator-N）
    QString label; ///< submenu 默认标题
    bool visible = true;
    QString section;  ///< 旧版分段元数据（读入保留、不参与渲染）
    QString alias;    ///< 用户别名（动作/子菜单显示名覆盖，≤40 字）
    bool hasIcon = false;  ///< 节点里写了 `icon`（旧版 `"icon" in node`）
    IconOverride icon;     ///< 图标覆写（`hasIcon == false` 时恒为 Default）
    QList<Node> children;
};

/// 一个已注册动作的元信息。
struct ActionInfo {
    QString id;
    QString label;       ///< 默认显示名（对齐旧版 ACTION_LABELS）
    bool checkable = false;
    QString icon;        ///< 默认内置图标名（旧版各建造器实际画的那一枚；空 = 没有）
};

/// C++ 支持的全部右键菜单动作（注册表）。
const QList<ActionInfo> &registeredActions();
QSet<QString> registeredIds();
/// 动作默认显示名；未知 id 返回 id 本身。
QString defaultLabel(const QString &actionId);
/// 动作默认图标名（旧版各建造器实际画的那一枚）；没有默认图标或未知 id 返回空串。
QString defaultIconName(const QString &actionId);

/// 布局编辑器「选择内置图标」的候选（旧版 `CUSTOM_ICON_CHOICES`，去掉已删功能
/// 「余额」那一枚）：`default` 回默认、`none` 不显示、其余是内置图标名。
const QList<IconChoice> &builtinIconChoices();

/// 图标覆写 ↔ JSON（旧版 `resolve_menu_layout` 的清洗口径）：文件路径 ≤2048 字、
/// 显示方式归一到 contain / cover；字符串 ≤40 字，`"default"` 回默认、`"none"` /
/// `null` / 空串 = 不显示；其它值按未知图标名处理（兜底圆圈）。
IconOverride iconFromJson(const QJsonValue &value);
QJsonValue iconToJson(const IconOverride &icon);

/// 内置默认布局（`modern-default-v1`，内容是 C++ 能力集与旧版菜单顺序的交集）。
QJsonObject defaultLayout();
/// 默认布局的节点（解析后的副本）。
QList<Node> defaultNodes();

/// 把旧版 `section` 隐式分段升级为显式分割线节点（幂等）。
QJsonObject materializeImplicitSeparators(const QJsonObject &rawLayout);

/// 解析结果。
struct Resolved {
    QList<Node> nodes;
    QString source;  ///< "default" / "user" / "normalized" / "fallback"
    QStringList diagnostics;
    QStringList normalization;
};

/// 解析布局（`rawOverride` 为空对象 = 没有用户覆写）。
/// `available` = 运行时可用动作集（如彩蛋关闭时去掉 ojingjing）。
Resolved resolve(const QJsonObject &rawOverride, const QSet<QString> &available);

/// 节点 ↔ JSON。
QJsonObject nodeToJson(const Node &node);
QList<Node> nodesFromJson(const QJsonArray &array);
/// 把节点列表序列化为用户覆写布局（`layout_id=user`）。
QJsonObject toOverrideLayout(const QList<Node> &nodes);
/// 读一份覆写布局的节点（不解析/不过滤，仅解析结构；空对象返回空列表）。
QList<Node> parseNodes(const QJsonObject &layout);

/// 两个节点列表结构等价（含隐藏项、顺序、别名；用于判断「是否等于默认布局」）。
bool nodesEqual(const QList<Node> &a, const QList<Node> &b);

/// 清洗一份覆写布局（读配置/保存时用）：丢掉已退役动作节点
/// （旧版残留 `mouse_through`），并规范字段长度。非对象返回空对象。
QJsonObject sanitizeOverride(const QJsonObject &raw);

/// 为编辑器准备可编辑节点树：用户覆写 → 合并新默认动作 → 物化分割线 →
/// 若是空则用默认树。
QList<Node> editableNodes(const QJsonObject &rawOverride);

}  // namespace pet::menulayout
