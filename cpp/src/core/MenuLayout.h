#pragma once

/// 右键菜单版本化布局域（M4-T21，移植自旧版 `pet/menu_layout.py`）。
///
/// 布局是一棵最多一层子菜单的节点树：
/// - `action`：动作 id（见 `registeredActions()`），`visible=false` 表示隐藏
///   （编辑器的「删除」语义 = 隐藏），`alias` 是用户改的名字；
/// - `separator`：显式分割线节点（旧版 `section` 隐式分段由
///   `materializeImplicitSeparators` 升级成显式节点）；
/// - `submenu`：一层子菜单，`label` 是默认标题、`alias` 覆盖它。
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
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace pet::menulayout {

/// 节点类型常量（避免拼写漂移）。
inline constexpr const char *kTypeAction = "action";
inline constexpr const char *kTypeSeparator = "separator";
inline constexpr const char *kTypeSubmenu = "submenu";

struct Node {
    QString type;  ///< "action" / "separator" / "submenu"
    QString id;    ///< action id 或自定义节点 id（分隔线 user.separator-N）
    QString label; ///< submenu 默认标题
    bool visible = true;
    QString section;  ///< 旧版分段元数据（读入保留、不参与渲染）
    QString alias;    ///< 用户别名（动作/子菜单显示名覆盖，≤40 字）
    QList<Node> children;
};

/// 一个已注册动作的元信息。
struct ActionInfo {
    QString id;
    QString label;       ///< 默认显示名（对齐旧版 ACTION_LABELS）
    bool checkable = false;
};

/// C++ 支持的全部右键菜单动作（注册表）。
const QList<ActionInfo> &registeredActions();
QSet<QString> registeredIds();
/// 动作默认显示名；未知 id 返回 id 本身。
QString defaultLabel(const QString &actionId);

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
