#include "core/SettingsSearch.h"

#include <QSet>

namespace pet::settingssearch {

const QList<QPair<QString, QStringList>> &aliases()
{
    static const QList<QPair<QString, QStringList>> table = {
        {QStringLiteral("开机启动"), {QStringLiteral("autostart")}},
        {QStringLiteral("自启动"), {QStringLiteral("autostart")}},
        {QStringLiteral("壁纸"), {QStringLiteral("chatBg"), QStringLiteral("chat_background")}},
        {QStringLiteral("快捷键"), {QStringLiteral("hotkey"), QStringLiteral("lookScreen")}},
        {QStringLiteral("热键"), {QStringLiteral("hotkey"), QStringLiteral("lookScreen")}},
        {QStringLiteral("录音上限"), {QStringLiteral("voiceMaxSeconds")}},
        {QStringLiteral("录音时长"), {QStringLiteral("voiceMaxSeconds")}},
        {QStringLiteral("直播捕获"), {QStringLiteral("windowStreamCaptureMode")}},
        {QStringLiteral("OBS"), {QStringLiteral("windowStreamCaptureMode")}},
        {QStringLiteral("碰撞"), {QStringLiteral("collisionEnabled")}},
        {QStringLiteral("副屏"), {QStringLiteral("crossScreen"), QStringLiteral("allow_cross_screen")}},
        {QStringLiteral("多屏"), {QStringLiteral("crossScreen"), QStringLiteral("allow_cross_screen")}},
        {QStringLiteral("tts"), {QStringLiteral("edgeTts"), QStringLiteral("voice")}},
        {QStringLiteral("语音合成"), {QStringLiteral("edgeTts"), QStringLiteral("voice")}},
        {QStringLiteral("agent 联动"), {QStringLiteral("dialogueMode"), QStringLiteral("agentDsh")}},
        {QStringLiteral("agent联动"), {QStringLiteral("dialogueMode"), QStringLiteral("agentDsh")}},
        {QStringLiteral("弹幕"), {QStringLiteral("danmaku"), QStringLiteral("dsh")}},
        {QStringLiteral("翻译"), {QStringLiteral("translat")}},
        {QStringLiteral("天气"), {QStringLiteral("weatherEnabled"), QStringLiteral("weatherCity"),
                                  QStringLiteral("weather"), QStringLiteral("城市")}},
        {QStringLiteral("密钥"), {QStringLiteral("apiKey"), QStringLiteral("token")}},
        {QStringLiteral("恢复默认"), {QStringLiteral("resetDefaults")}},
        {QStringLiteral("重置"), {QStringLiteral("resetDefaults")}},
        {QStringLiteral("导出"), {QStringLiteral("exportConfig")}},
        {QStringLiteral("导入"), {QStringLiteral("importConfig")}},
    };
    return table;
}

static QSet<QString> aliasTargets(const QString &loweredQuery)
{
    QSet<QString> targets;
    for (const auto &pair : aliases()) {
        if (!loweredQuery.contains(pair.first.toLower()))
            continue;
        for (const QString &target : pair.second)
            targets.insert(target.toLower());
    }
    return targets;
}

QStringList findMatches(const QList<Entry> &entries, const QString &query)
{
    const QString lowered = query.trimmed().toLower();
    if (lowered.isEmpty())
        return {};
    const QSet<QString> targets = aliasTargets(lowered);
    QStringList result;
    QSet<QString> seen;
    auto append = [&result, &seen](const Entry &entry) {
        if (seen.contains(entry.key))
            return;
        seen.insert(entry.key);
        result.append(entry.key);
    };
    for (const Entry &entry : entries) {
        if (entry.text.toLower().contains(lowered))
            append(entry);
    }
    for (const Entry &entry : entries) {
        const QString key = entry.key.toLower();
        for (const QString &target : targets) {
            if (key.contains(target)) {
                append(entry);
                break;
            }
        }
    }
    return result;
}

}  // namespace pet::settingssearch
