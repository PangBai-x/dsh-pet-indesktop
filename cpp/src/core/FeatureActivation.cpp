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
        FeatureSpec{
            .id = QStringLiteral("weather"), .name = QStringLiteral("天气"),
            .desc = QStringLiteral("按城市查看实时天气，右键菜单里切换城市。"),
            .category = QStringLiteral("生活"),
            .entryNames = {QStringLiteral("「查看天气」「天气城市」")},
            .searchAliases = {QStringLiteral("天气"), QStringLiteral("天气预报"),
                              QStringLiteral("气温"), QStringLiteral("城市"),
                              QStringLiteral("weather"), QStringLiteral("forecast")},
            .pinned = true, .needsNetwork = true},
        FeatureSpec{
            .id = QStringLiteral("divination"), .name = QStringLiteral("抽签"),
            .desc = QStringLiteral("每天抽一支签，可以念出来，也可以每天提醒一次。"),
            .category = QStringLiteral("生活"),
            .entryNames = {QStringLiteral("「抽支签」")},
            .searchAliases = {QStringLiteral("抽签"), QStringLiteral("每日一签"),
                              QStringLiteral("求签"), QStringLiteral("运势"),
                              QStringLiteral("divination"), QStringLiteral("fortune")},
            .pinned = true},
        FeatureSpec{
            .id = QStringLiteral("todo"), .name = QStringLiteral("待办提醒"),
            .desc = QStringLiteral("到点提醒待办事项，可提前几分钟通知并语音播报。"),
            .category = QStringLiteral("生活"),
            .entryNames = {QStringLiteral("「待办提醒」面板与到点通知")},
            .searchAliases = {QStringLiteral("待办"), QStringLiteral("提醒"),
                              QStringLiteral("任务"), QStringLiteral("todo"),
                              QStringLiteral("reminder")},
            .pinned = true},
        FeatureSpec{
            .id = QStringLiteral("festival"), .name = QStringLiteral("节日提醒"),
            .desc = QStringLiteral("节日与节气提醒，支持自定义文案和生日提醒。"),
            .category = QStringLiteral("生活"),
            .entryNames = {QStringLiteral("「节日提醒」设置组与提醒气泡")},
            .searchAliases = {QStringLiteral("节日"), QStringLiteral("节气"),
                              QStringLiteral("生日"), QStringLiteral("农历"),
                              QStringLiteral("festival"), QStringLiteral("holiday")},
            .pinned = true},
        FeatureSpec{
            .id = QStringLiteral("voice"), .name = QStringLiteral("语音"),
            .desc = QStringLiteral("语音报时与台词朗读：优先用插件合成（音色在插件里配），本地引擎只留 edge。"),
            .category = QStringLiteral("声音"),
            .entryNames = {QStringLiteral("「语音报时」「点击台词朗读」「助手回复朗读」")},
            .searchAliases = {QStringLiteral("语音"), QStringLiteral("报时"),
                              QStringLiteral("朗读"), QStringLiteral("朗读台词"),
                              QStringLiteral("音色"), QStringLiteral("TTS"),
                              QStringLiteral("voice"), QStringLiteral("speech")},
            .pinned = true, .needsNetwork = true, .needsBrain = true},
        FeatureSpec{
            .id = QStringLiteral("voice_input"), .name = QStringLiteral("语音输入"),
            .desc = QStringLiteral("在「常规 → 快捷键」给录音/发送/截图并发送各绑一个键；录音键空闲时连按两下开始录音。"),
            .category = QStringLiteral("声音"),
            .hardRequires = {QStringLiteral("chat")},
            .entryNames = {QStringLiteral("三热键（录音 / 发送 / 截图并发送，出厂不绑、可自配）")},
            .searchAliases = {QStringLiteral("语音输入"), QStringLiteral("录音"),
                              QStringLiteral("麦克风"), QStringLiteral("说话"),
                              QStringLiteral("语音识别"), QStringLiteral("voice input"),
                              QStringLiteral("STT"), QStringLiteral("microphone")},
            .pinned = true, .needsNetwork = true, .needsBrain = true},
        FeatureSpec{
            .id = QStringLiteral("chat"), .name = QStringLiteral("AI 对话"),
            .desc = QStringLiteral("和桌宠聊天；会话、人格、记忆、模型与工具都在 DSH 侧。"),
            .category = QStringLiteral("智能"),
            .entryNames = {QStringLiteral("「AI 对话」聊天窗口与快捷聊天")},
            .searchAliases = {QStringLiteral("对话"), QStringLiteral("AI"),
                              QStringLiteral("聊天"), QStringLiteral("模型"),
                              QStringLiteral("API"), QStringLiteral("chat"),
                              QStringLiteral("llm")},
            .pinned = true, .needsNetwork = true, .needsBrain = true, .needsPaid = true},
        FeatureSpec{
            .id = QStringLiteral("file_interpret"), .name = QStringLiteral("文件解读"),
            .desc = QStringLiteral("把文件拖到桌宠身上，让它读一遍并告诉你里面写了什么。"),
            .category = QStringLiteral("智能"),
            .hardRequires = {QStringLiteral("chat")},
            .entryNames = {QStringLiteral("拖文件到桌宠身上解读")},
            .searchAliases = {QStringLiteral("文件解读"), QStringLiteral("拖文件"),
                              QStringLiteral("读文件"), QStringLiteral("文件识别"),
                              QStringLiteral("file"), QStringLiteral("document")},
            .needsNetwork = true, .needsBrain = true, .needsPaid = true},
        FeatureSpec{
            .id = QStringLiteral("vision"), .name = QStringLiteral("看看屏幕"),
            .desc = QStringLiteral("看一眼屏幕或框选一块区域截图，让 AI 描述、翻译或回答问题。"),
            .category = QStringLiteral("智能"),
            .hardRequires = {QStringLiteral("chat")},
            .entryNames = {QStringLiteral("「看看屏幕」「截图提问」及对应全局快捷键")},
            .searchAliases = {QStringLiteral("看看屏幕"), QStringLiteral("截图"),
                              QStringLiteral("识屏"), QStringLiteral("视觉"),
                              QStringLiteral("看图"), QStringLiteral("vision"),
                              QStringLiteral("screenshot"), QStringLiteral("OCR")},
            .needsNetwork = true, .needsBrain = true, .needsPaid = true,
            .needsExternalProcess = true},
        FeatureSpec{
            .id = QStringLiteral("proactive"), .name = QStringLiteral("主动识屏"),
            .desc = QStringLiteral("你在某个窗口停留久了，它会主动看一眼并给出建议。"),
            .category = QStringLiteral("智能"),
            .hardRequires = {QStringLiteral("chat"), QStringLiteral("vision")},
            .entryNames = {QStringLiteral("「主动识屏」与停留建议气泡")},
            .searchAliases = {QStringLiteral("主动识屏"), QStringLiteral("主动"),
                              QStringLiteral("看一眼"), QStringLiteral("建议"),
                              QStringLiteral("proactive")},
            .needsNetwork = true, .needsBrain = true, .needsPaid = true},
        FeatureSpec{
            .id = QStringLiteral("agent_link"), .name = QStringLiteral("Agent 联动"),
            .desc = QStringLiteral("把 DSH、Claude Code、Cursor、OpenCode 的工作进度接到桌宠气泡与动作。"),
            .category = QStringLiteral("联动"),
            .entryNames = {QStringLiteral("「Agent 联动」与状态气泡")},
            .searchAliases = {QStringLiteral("Agent"), QStringLiteral("联动"),
                              QStringLiteral("DSH"), QStringLiteral("Claude"),
                              QStringLiteral("Cursor"), QStringLiteral("OpenCode"),
                              QStringLiteral("harness")},
            .needsNetwork = true, .needsBrain = true, .needsExternalProcess = true},
        FeatureSpec{
            .id = QStringLiteral("system_tools"), .name = QStringLiteral("系统工具"),
            .desc = QStringLiteral("把其它程序暂时用不到的物理内存交还系统（Windows）。"),
            .category = QStringLiteral("系统"),
            .entryNames = {QStringLiteral("「回收内存」")},
            .searchAliases = {QStringLiteral("系统工具"), QStringLiteral("回收内存"),
                              QStringLiteral("内存"), QStringLiteral("memory")},
            .pinned = true},
        FeatureSpec{
            .id = QStringLiteral("live"), .name = QStringLiteral("直播弹幕"),
            .desc = QStringLiteral("直播间的谢礼/主人/弹幕回复送到桌宠头顶（气泡 + 朗读），聊天窗不动。"),
            .category = QStringLiteral("联动"),
            .hardRequires = {QStringLiteral("chat")},
            .entryNames = {QStringLiteral("直播回复的头顶气泡与朗读（配置在 DSH 插件 live 页）")},
            .searchAliases = {QStringLiteral("直播"), QStringLiteral("弹幕"),
                              QStringLiteral("B站"), QStringLiteral("bilibili"),
                              QStringLiteral("谢礼"), QStringLiteral("live"),
                              QStringLiteral("danmaku")},
            .needsNetwork = true, .needsBrain = true, .needsPaid = true},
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

DependencyResolution resolveDependenciesDetailed(const QStringList &enabled)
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
    DependencyResolution out;
    for (const QString &id : requested) {
        for (const FeatureSpec &spec : features()) {
            if (spec.id != id)
                continue;
            QStringList missing;
            for (const QString &req : spec.hardRequires) {
                if (!satisfied.contains(req))
                    missing.append(req);
            }
            if (missing.isEmpty())
                out.active.append(id);
            else
                out.blocked.insert(id, missing);
            break;
        }
    }
    return out;
}

QStringList resolveDependencies(const QStringList &enabled)
{
    return resolveDependenciesDetailed(enabled).active;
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
