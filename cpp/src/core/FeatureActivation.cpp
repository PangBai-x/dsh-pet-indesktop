#include "core/FeatureActivation.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QSet>

namespace pet::featureactivation {

namespace {

int g_version = 1;
QStringList g_snapshot;  ///< 空且未冻结时靠 g_frozen 区分「空集」与「未冻结」
bool g_frozen = false;

QSet<QString> idSet()
{
    static const QSet<QString> ids = [] {
        QSet<QString> out;
        for (const FeatureSpec &spec : features())
            out.insert(spec.id);
        return out;
    }();
    return ids;
}

/// 新装判定：config.json 存在，或有 slot 档案/会话目录痕迹即按升级处理。
bool isUpgradeInstall(const QString &dataDir)
{
    if (dataDir.trimmed().isEmpty())
        return true;
    const QDir dir(dataDir);
    if (QFileInfo::exists(dir.filePath(QStringLiteral("config.json"))))
        return true;
    const QStringList entries = dir.entryList({QStringLiteral("config-slot-*.json")}, QDir::Files);
    if (!entries.isEmpty())
        return true;
    if (QFileInfo(dir.filePath(QStringLiteral("sessions"))).isDir())
        return true;
    return false;  // 无法读取时保守按升级（全基线）
}

}  // namespace

const QList<FeatureSpec> &features()
{
    static const QList<FeatureSpec> list = {
        {QStringLiteral("weather"), QStringLiteral("天气"), QStringLiteral("天气查询与提醒"),
         QStringLiteral("生活"), {}, {QStringLiteral("查看天气"), QStringLiteral("天气城市")},
         true, true},
        {QStringLiteral("divination"), QStringLiteral("抽签"), QStringLiteral("抽签求签趣味互动"),
         QStringLiteral("生活"), {}, {QStringLiteral("抽支签")}, true, false},
        {QStringLiteral("todo"), QStringLiteral("待办提醒"), QStringLiteral("待办面板与到点通知"),
         QStringLiteral("生活"), {}, {QStringLiteral("待办提醒")}, true, false},
        {QStringLiteral("festival"), QStringLiteral("节日提醒"), QStringLiteral("节日与生日祝福"),
         QStringLiteral("生活"), {}, {QStringLiteral("节日提醒")}, true, false},
        {QStringLiteral("voice"), QStringLiteral("语音"), QStringLiteral("报时/台词朗读/回复朗读"),
         QStringLiteral("声音"), {},
         {QStringLiteral("语音报时"), QStringLiteral("点击台词朗读"), QStringLiteral("助手回复朗读")},
         true, true},
        {QStringLiteral("voice_input"), QStringLiteral("语音输入"), QStringLiteral("录音与语音发送"),
         QStringLiteral("声音"), {QStringLiteral("chat")}, {QStringLiteral("三热键")}, true, true},
        {QStringLiteral("chat"), QStringLiteral("AI 对话"), QStringLiteral("聊天气泡与快捷对话"),
         QStringLiteral("智能"), {}, {QStringLiteral("AI 对话")}, true, true},
        {QStringLiteral("file_interpret"), QStringLiteral("文件解读"), QStringLiteral("拖文件到桌宠身上解读"),
         QStringLiteral("智能"), {QStringLiteral("chat")}, {QStringLiteral("文件解读")}, false, true},
        {QStringLiteral("vision"), QStringLiteral("看看屏幕"), QStringLiteral("看看屏幕与截图提问"),
         QStringLiteral("智能"), {QStringLiteral("chat")},
         {QStringLiteral("看看屏幕"), QStringLiteral("截图提问")}, false, true},
        {QStringLiteral("proactive"), QStringLiteral("主动识屏"), QStringLiteral("主动识屏与停留建议"),
         QStringLiteral("智能"), {QStringLiteral("chat"), QStringLiteral("vision")},
         {QStringLiteral("主动识屏")}, false, true},
        {QStringLiteral("agent_link"), QStringLiteral("Agent 联动"), QStringLiteral("多 Agent 状态联动"),
         QStringLiteral("联动"), {}, {QStringLiteral("Agent 联动")}, false, true},
        {QStringLiteral("system_tools"), QStringLiteral("系统工具"), QStringLiteral("回收内存"),
         QStringLiteral("系统"), {}, {QStringLiteral("回收内存")}, true, false},
        {QStringLiteral("live"), QStringLiteral("直播弹幕"), QStringLiteral("直播回复气泡与朗读"),
         QStringLiteral("联动"), {QStringLiteral("chat")}, {QStringLiteral("直播弹幕")}, false, true},
    };
    return list;
}

QStringList baseline()
{
    static const QStringList ids = {
        QStringLiteral("weather"), QStringLiteral("divination"), QStringLiteral("todo"),
        QStringLiteral("festival"), QStringLiteral("voice"), QStringLiteral("voice_input"),
        QStringLiteral("chat"), QStringLiteral("file_interpret"), QStringLiteral("vision"),
        QStringLiteral("proactive"), QStringLiteral("agent_link"), QStringLiteral("system_tools"),
    };
    return ids;
}

Normalized normalizeEnabled(const QJsonValue &raw)
{
    Normalized out;
    if (!raw.isArray())
        return out;
    const QJsonArray array = raw.toArray();
    QSet<QString> seen;
    for (const QJsonValue &item : array) {
        if (!item.isString())
            return {};  // 元素损坏：整体判无效，绝不拿默认值顶掉用户数据
        const QString id = item.toString().trimmed();
        if (id.isEmpty())
            continue;
        if (!idSet().contains(id)) {
            if (!seen.contains(id)) {
                out.unknown.append(id);
                seen.insert(id);
            }
            continue;
        }
        if (!seen.contains(id)) {
            out.enabled.append(id);
            seen.insert(id);
        }
    }
    out.valid = true;
    return out;
}

QStringList resolveDependencies(const QStringList &enabled)
{
    // M4-T95：对齐旧版 features.py::resolve_dependencies —— requested 原样（归一化已知
    // id、保序去重），satisfied = requested ∪ pinned；任一硬依赖不在 satisfied 的模块
    // 进 blocked 不计入 active。**不替用户启用前置**（启用 A 依赖 B ≠ 自动启用 B）。
    QSet<QString> requestedSet;
    QStringList requested;
    for (const QString &raw : enabled) {
        const QString id = raw.trimmed();
        if (id.isEmpty() || !idSet().contains(id) || requestedSet.contains(id))
            continue;
        requestedSet.insert(id);
        requested.append(id);
    }
    QSet<QString> satisfied = requestedSet;
    for (const FeatureSpec &spec : features()) {
        if (spec.pinned)
            satisfied.insert(spec.id);
    }
    QStringList active;
    for (const QString &id : requested) {
        for (const FeatureSpec &spec : features()) {
            if (spec.id != id)
                continue;
            bool blocked = false;
            for (const QString &req : spec.hardRequires) {
                if (!satisfied.contains(req)) {
                    blocked = true;
                    break;
                }
            }
            if (!blocked)
                active.append(id);
            break;
        }
    }
    return active;
}

QStringList decideAndFreeze(const QString &dataDir, const QJsonValue &raw)
{
    if (raw.isNull() || raw.isUndefined()) {
        const QStringList initial = isUpgradeInstall(dataDir) ? baseline() : QStringList();
        g_snapshot = initial;  // 快照 = 初始启用集原样（不补 pinned / 不补前置）
        g_frozen = true;
        return g_snapshot;
    }
    if (!raw.isObject()) {
        g_snapshot = baseline();  // 损坏：保守全基线
        g_frozen = true;
        return g_snapshot;
    }
    const QJsonObject obj = raw.toObject();
    if (obj.value(QStringLiteral("version")).toInt(-1) != g_version
        || !obj.value(QStringLiteral("enabled")).isArray()) {
        g_snapshot = baseline();
        g_frozen = true;
        return g_snapshot;
    }
    const Normalized norm = normalizeEnabled(obj.value(QStringLiteral("enabled")));
    if (!norm.valid) {
        g_snapshot = baseline();
        g_frozen = true;
        return g_snapshot;
    }
    g_snapshot = norm.enabled;  // 用户选择原样（未知 id 不进快照，pinned/前置不代写）
    g_frozen = true;
    return g_snapshot;
}

bool isActive(const QString &featureId)
{
    if (!idSet().contains(featureId))
        return true;  // 核心能力 / 未知 id 不受门控
    if (!g_frozen)
        return true;
    for (const FeatureSpec &spec : features()) {
        if (spec.id == featureId) {
            if (spec.pinned)
                return true;
            // 旧版 feature_activation.is_active：feature_id ∈ resolve_dependencies(snapshot).active
            return resolveDependencies(g_snapshot).contains(featureId);
        }
    }
    return true;
}

RuntimeGates runtimeGates()
{
    RuntimeGates gates;
    gates.vision = isActive(QStringLiteral("vision"));
    gates.fileInterpret = isActive(QStringLiteral("file_interpret"));
    gates.proactive = isActive(QStringLiteral("proactive"));
    gates.agentLink = isActive(QStringLiteral("agent_link"));
    gates.live = isActive(QStringLiteral("live"));
    return gates;
}

QMap<QString, QString> filterHotkeyBindings(const QMap<QString, QString> &bindings)
{
    const RuntimeGates gates = runtimeGates();
    const bool voiceInput = isActive(QStringLiteral("voice_input"));
    QMap<QString, QString> out;
    for (auto it = bindings.constBegin(); it != bindings.constEnd(); ++it) {
        const QString &action = it.key();
        if (!gates.vision
            && (action == QLatin1String("look_screen")
                || action == QLatin1String("screen_capture")))
            continue;
        if (!voiceInput
            && (action == QLatin1String("voice_record")
                || action == QLatin1String("voice_send")
                || action == QLatin1String("voice_capture_send")))
            continue;
        out.insert(action, it.value());
    }
    return out;
}

bool liveRelayWanted(bool dshEnabled)
{
    return isActive(QStringLiteral("live")) && dshEnabled;
}

QJsonObject makeActivationBlock(const QStringList &enabled)
{
    const Normalized norm = normalizeEnabled(QJsonArray::fromStringList(enabled));
    QJsonObject out;
    out.insert(QStringLiteral("version"), g_version);
    // M4-T95：只写归一化后的用户选择原样（旧版 write_enabled）；不代写 pinned / 前置依赖。
    out.insert(QStringLiteral("enabled"), QJsonArray::fromStringList(norm.enabled));
    return out;
}

}  // namespace pet::featureactivation
