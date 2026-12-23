#include "core/ProactiveScreen.h"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QRecursiveMutex>
#include <QRegularExpression>
#include <QSaveFile>

#include <bit>
#include <optional>

namespace pet {
namespace proactive {

namespace {

double defaultClock() {
    return static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / 1000.0;
}

QString defaultToday() {
    return QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
}

double clampDouble(const QJsonValue &value, double defaultValue, double minimum,
                   double maximum) {
    if (!value.isDouble())
        return defaultValue;
    const double num = value.toDouble(defaultValue);
    return qBound(minimum, num, maximum);
}

int clampInt(const QJsonValue &value, int defaultValue, int minimum, int maximum) {
    return static_cast<int>(qRound(clampDouble(value, defaultValue, minimum, maximum)));
}

/// fnmatch 语义（`*` `?` `[seq]` `[!seq]`，其余字符字面匹配）→ 大小写不敏感正则。
QRegularExpression fnmatchRegex(const QString &pattern) {
    QString regex;
    regex.reserve(pattern.size() * 2 + 4);
    for (int i = 0; i < pattern.size(); ++i) {
        const QChar ch = pattern.at(i);
        if (ch == QLatin1Char('*')) {
            regex += QStringLiteral(".*");
        } else if (ch == QLatin1Char('?')) {
            regex += QLatin1Char('.');
        } else if (ch == QLatin1Char('[')) {
            // 字符类：读到 ]（或结尾按字面处理）；前导 ! 转 ^；其余保留（含 - 区段）
            int end = -1;
            for (int j = i + 1; j < pattern.size(); ++j) {
                if (pattern.at(j) == QLatin1Char(']')) {
                    end = j;
                    break;
                }
            }
            if (end < 0) {
                regex += QRegularExpression::escape(ch);
                continue;
            }
            QString body = pattern.mid(i + 1, end - i - 1);
            if (body.startsWith(QLatin1Char('!')))
                body = QLatin1Char('^') + body.mid(1);
            regex += QLatin1Char('[');
            regex += body;
            regex += QLatin1Char(']');
            i = end;
        } else {
            regex += QRegularExpression::escape(ch);
        }
    }
    return QRegularExpression(regex, QRegularExpression::CaseInsensitiveOption);
}

QJsonValue rawValue(const QJsonObject &raw, const QString &key) {
    return raw.value(key);
}

bool rawBool(const QJsonObject &raw, const QString &key, bool defaultValue) {
    const QJsonValue v = raw.value(key);
    return v.isBool() ? v.toBool()
                      : (v.isDouble() ? v.toDouble() != 0.0 : defaultValue);
}

QString stateKeyDate() { return QStringLiteral("date"); }

}  // namespace

// ── 预设与有效配置 ─────────────────────────────────────────────────────────

PresetTriple presetDefaults(const QString &preset) {
    if (preset == QLatin1String("quiet"))
        return {90, 10.0, 8};
    if (preset == QLatin1String("active"))
        return {20, 3.0, 25};
    return {45, 5.0, 15};  // balanced（非法预设也回退这里）
}

EffectiveConfig effectiveProactiveConfig(const QJsonObject &raw) {
    EffectiveConfig result;
    result.enabled = rawBool(raw, QStringLiteral("enabled"), kDefaultEnabled);
    result.dryRun = rawBool(raw, QStringLiteral("dry_run"), kDefaultDryRun);
    result.allowWhenMouseThrough =
        rawBool(raw, QStringLiteral("allow_when_mouse_through"), kDefaultAllowMouseThrough);
    result.requireIdle = rawBool(raw, QStringLiteral("require_idle"), kDefaultRequireIdle);
    result.preCue = rawBool(raw, QStringLiteral("pre_cue"), kDefaultPreCue);

    QString preset = raw.value(QStringLiteral("preset")).toString().trimmed().toLower();
    if (preset != QLatin1String("quiet") && preset != QLatin1String("balanced") &&
        preset != QLatin1String("active") && preset != QLatin1String("custom"))
        preset = QStringLiteral("balanced");
    result.preset = preset;

    // 预设覆盖三项（custom 不覆盖）
    if (preset != QLatin1String("custom")) {
        const PresetTriple triple = presetDefaults(preset);
        result.dwellSeconds = triple.dwellSeconds;
        result.cooldownMinutes = triple.cooldownMinutes;
        result.dailyCap = triple.dailyCap;
    }

    // 用户手动配置覆盖（存在才覆盖；预设值是基底）
    const QJsonValue dwell = raw.value(QStringLiteral("dwell_seconds"));
    if (dwell.isDouble())
        result.dwellSeconds = clampInt(dwell, 45, 15, 600);
    const QJsonValue cooldown = raw.value(QStringLiteral("cooldown_minutes"));
    if (cooldown.isDouble())
        result.cooldownMinutes = clampDouble(cooldown, 5.0, 0.5, 120.0);
    const QJsonValue cap = raw.value(QStringLiteral("daily_cap"));
    if (cap.isDouble())
        result.dailyCap = clampInt(cap, 15, 1, 9999);
    const QJsonValue interval = raw.value(QStringLiteral("min_request_interval_seconds"));
    if (interval.isDouble())
        result.minRequestIntervalSeconds = clampInt(interval, 60, 30, 3600);
    const QJsonValue threshold = raw.value(QStringLiteral("change_threshold"));
    if (threshold.isDouble())
        result.changeThreshold = clampInt(threshold, 8, 0, 32);
    const QJsonValue minIdle = raw.value(QStringLiteral("min_idle_seconds"));
    if (minIdle.isDouble())
        result.minIdleSeconds = clampInt(minIdle, 30, 0, 3600);

    // require_idle=false 时生效值视为 0（旧版口径：保留原始键，生效值归零）
    if (!result.requireIdle)
        result.minIdleSeconds = 0;

    const QJsonValue whitelist = raw.value(QStringLiteral("whitelist"));
    if (whitelist.isArray()) {
        const QJsonArray array = whitelist.toArray();
        for (const QJsonValue &item : array) {
            const QString rule = item.toString().trimmed();
            if (!rule.isEmpty())
                result.whitelist.append(rule);
        }
    }
    return result;
}

// ── 纯逻辑 ────────────────────────────────────────────────────────────────

bool matchProcessWhitelist(const QStringList &rules, const QString &processName,
                           const QString &windowTitle) {
    if (rules.isEmpty())
        return false;
    const QString proc = processName.trimmed().toLower();
    const QString title = windowTitle.trimmed().toLower();
    for (const QString &rawRule : rules) {
        const QString rule = rawRule.trimmed();
        if (rule.isEmpty())
            continue;
        const QString lower = rule.toLower();
        if (lower.startsWith(QLatin1String("title:"))) {
            const QString pattern = lower.mid(6).trimmed();
            if (pattern.isEmpty() || title.isEmpty())
                continue;
            if (fnmatchRegex(pattern).match(title).hasMatch())
                return true;
        } else {
            if (proc.isEmpty())
                continue;
            if (fnmatchRegex(lower).match(proc).hasMatch())
                return true;
        }
    }
    return false;
}

quint64 imageDhash(const QImage &image) {
    if (image.isNull())
        return 0;
    QImage gray = image.convertToFormat(QImage::Format_Grayscale8);
    gray = gray.scaled(9, 8, Qt::IgnoreAspectRatio, Qt::FastTransformation);
    if (gray.isNull() || gray.width() != 9 || gray.height() != 8)
        return 0;
    quint64 diff = 0;
    for (int row = 0; row < 8; ++row) {
        const uchar *line = gray.constScanLine(row);
        for (int col = 0; col < 8; ++col) {
            diff = (diff << 1) | (line[col] > line[col + 1] ? 1u : 0u);
        }
    }
    return diff;
}

int hammingDistance(quint64 a, quint64 b) {
    return std::popcount(a ^ b);
}

QString classifyActivity(const QString &process, const QString &title) {
    const QString proc = process.trimmed().toLower();
    const QString tit = title.trimmed().toLower();
    if (proc.isEmpty() && tit.isEmpty())
        return QStringLiteral("桌面上");

    // 写代码
    static const QStringList codeProcs = {QStringLiteral("code.exe"), QStringLiteral("vscode"),
                                          QStringLiteral("devenv.exe"), QStringLiteral("pycharm"),
                                          QStringLiteral("idea64.exe"), QStringLiteral("clion"),
                                          QStringLiteral("webstorm"), QStringLiteral("sublime"),
                                          QStringLiteral("cursor.exe"), QStringLiteral("nvim"),
                                          QStringLiteral("vim")};
    static const QStringList codeTitles = {QStringLiteral("visual studio"),
                                           QStringLiteral("sublime text"),
                                           QStringLiteral("写代码")};
    for (const QString &k : codeProcs)
        if (proc.contains(k))
            return QStringLiteral("写代码");
    for (const QString &k : codeTitles)
        if (tit.contains(k))
            return QStringLiteral("写代码");

    // 看视频
    static const QStringList videoProcs = {QStringLiteral("potplayer64.exe"),
                                           QStringLiteral("vlc.exe"),
                                           QStringLiteral("bilibili.exe")};
    static const QStringList videoTitles = {
        QStringLiteral("bilibili"), QStringLiteral("哔哩哔哩"), QStringLiteral("youtube"),
        QStringLiteral("爱奇艺"),   QStringLiteral("iqiyi"),     QStringLiteral("腾讯视频"),
        QStringLiteral("youku"),    QStringLiteral("优酷"),      QStringLiteral("netflix"),
        QStringLiteral("potplayer"), QStringLiteral("vlc")};
    for (const QString &k : videoProcs)
        if (proc.contains(k))
            return QStringLiteral("看视频");
    for (const QString &k : videoTitles)
        if (tit.contains(k))
            return QStringLiteral("看视频");

    // 办公或看文档
    static const QStringList docProcs = {
        QStringLiteral("acrobat.exe"), QStringLiteral("acrodist.exe"),
        QStringLiteral("winword.exe"), QStringLiteral("excel.exe"),
        QStringLiteral("powerpnt.exe"), QStringLiteral("wps.exe"), QStringLiteral("wpp.exe"),
        QStringLiteral("et.exe"), QStringLiteral("foxitreader.exe")};
    static const QStringList docTitles = {QStringLiteral(".pdf"), QStringLiteral(".docx"),
                                          QStringLiteral(".xlsx"), QStringLiteral(".pptx"),
                                          QStringLiteral("word"), QStringLiteral("excel"),
                                          QStringLiteral("wps")};
    for (const QString &k : docProcs)
        if (proc.contains(k))
            return QStringLiteral("办公或看文档");
    for (const QString &k : docTitles)
        if (tit.contains(k))
            return QStringLiteral("办公或看文档");

    // 打游戏
    static const QStringList gameProcs = {QStringLiteral("steam.exe"),
                                          QStringLiteral("epicgameslauncher.exe"),
                                          QStringLiteral("leagueclient.exe"),
                                          QStringLiteral("genshinimpact.exe"),
                                          QStringLiteral("genshin"), QStringLiteral("starrail"),
                                          QStringLiteral("game"), QStringLiteral("unity")};
    static const QStringList gameTitles = {QStringLiteral("steam"), QStringLiteral("英雄联盟"),
                                           QStringLiteral("原神"), QStringLiteral("星穹铁道"),
                                           QStringLiteral("game")};
    for (const QString &k : gameProcs)
        if (proc.contains(k))
            return QStringLiteral("打游戏");
    for (const QString &k : gameTitles)
        if (tit.contains(k))
            return QStringLiteral("打游戏");

    // 浏览器上网
    static const QStringList browserProcs = {QStringLiteral("chrome.exe"),
                                             QStringLiteral("msedge.exe"),
                                             QStringLiteral("firefox.exe"),
                                             QStringLiteral("opera.exe"),
                                             QStringLiteral("brave.exe"),
                                             QStringLiteral("safari")};
    for (const QString &k : browserProcs)
        if (proc.contains(k))
            return QStringLiteral("上网");

    return QStringLiteral("在电脑前");
}

QString buildMemoryContext(const QString &lastActivity, const QString &currentActivity) {
    const QString last = lastActivity.trimmed();
    if (last.isEmpty() || last == currentActivity)
        return {};
    return QStringLiteral("上次看到你在%1，这次看到你在%2。").arg(last, currentActivity);
}

QString buildSyncMarker(const QString &processName, const QString &currentActivity) {
    QString marker = QStringLiteral("[主动识屏] 前台进程：%1")
                         .arg(processName.trimmed().isEmpty() ? QStringLiteral("未知")
                                                              : processName.trimmed());
    const QString act = currentActivity.trimmed();
    if (!act.isEmpty())
        marker += QStringLiteral("（%1）").arg(act);
    return marker;
}

bool dwellSatisfied(double enteredTs, double now, double dwellSeconds) {
    if (enteredTs <= 0)
        return false;
    return (now - enteredTs) >= dwellSeconds;
}

bool idleSatisfied(double lastInputSeconds, double minIdleSeconds) {
    return lastInputSeconds >= minIdleSeconds;
}

bool shouldWatch(bool visible, bool interacting, bool mouseThrough,
                 bool allowWhenMouseThrough) {
    if (!visible || interacting)
        return false;
    if (mouseThrough && !allowWhenMouseThrough)
        return false;
    return true;
}

// ── ProactiveLimiter ──────────────────────────────────────────────────────

ProactiveLimiter::ProactiveLimiter(const QString &statePath, ClockFn clock, TodayFn today)
    : m_rawPath(statePath), m_clock(clock ? std::move(clock) : defaultClock),
      m_today(today ? std::move(today) : defaultToday) {}

void ProactiveLimiter::setDryRun(bool dryRun) {
    m_dryRun = dryRun;
}

QString ProactiveLimiter::statePath() const {
    // dry_run 用固定名的独立文件（旧版口径），防止污染真实状态
    return m_dryRun
               ? QFileInfo(m_rawPath).dir().filePath(QStringLiteral("proactive_screen_dryrun_state.json"))
               : m_rawPath;
}

LimiterState ProactiveLimiter::coerceState(const QJsonObject &raw) const {
    LimiterState state;
    state.date = defaultToday();
    if (raw.isEmpty())
        return state;
    // 逐字段类型契约（缺陷 17）：任一字段类型非法 → 整份回退默认
    const QJsonValue date = raw.value(stateKeyDate());
    if (!date.isUndefined()) {
        if (!date.isString())
            return LimiterState{};
        state.date = date.toString();
    }
    const QJsonValue count = raw.value(QStringLiteral("count"));
    if (!count.isUndefined()) {
        if (!count.isDouble())
            return LimiterState{};
        state.count = static_cast<int>(count.toDouble());
    }
    const QJsonValue trigger = raw.value(QStringLiteral("last_trigger"));
    if (!trigger.isUndefined()) {
        if (!trigger.isDouble())
            return LimiterState{};
        state.lastTrigger = trigger.toDouble();
    }
    const QJsonValue request = raw.value(QStringLiteral("last_request"));
    if (!request.isUndefined()) {
        if (!request.isDouble())
            return LimiterState{};
        state.lastRequest = request.toDouble();
    }
    const QJsonValue failures = raw.value(QStringLiteral("consecutive_failures"));
    if (!failures.isUndefined()) {
        if (!failures.isDouble())
            return LimiterState{};
        state.consecutiveFailures = static_cast<int>(failures.toDouble());
    }
    const QJsonValue paused = raw.value(QStringLiteral("paused_until_date"));
    if (!paused.isUndefined()) {
        if (!paused.isString())
            return LimiterState{};
        state.pausedUntilDate = paused.toString();
    }
    return state;
}

LimiterState ProactiveLimiter::loadState() const {
    LimiterState state;
    QFile file(statePath());
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        file.close();
        if (doc.isObject())
            state = coerceState(doc.object());
    }
    // 跨天重置 count 与熔断状态
    const QString today = m_today();
    if (state.date != today) {
        state.date = today;
        state.count = 0;
        state.consecutiveFailures = 0;
        state.pausedUntilDate.clear();
    }
    return state;
}

bool ProactiveLimiter::saveState(const LimiterState &state) const {
    QJsonObject root;
    root.insert(stateKeyDate(), state.date);
    root.insert(QStringLiteral("count"), state.count);
    root.insert(QStringLiteral("last_trigger"), state.lastTrigger);
    root.insert(QStringLiteral("last_request"), state.lastRequest);
    root.insert(QStringLiteral("consecutive_failures"), state.consecutiveFailures);
    root.insert(QStringLiteral("paused_until_date"), state.pausedUntilDate);
    QDir().mkpath(QFileInfo(statePath()).path());
    QSaveFile file(statePath());
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return file.commit();
}

std::pair<bool, QString> ProactiveLimiter::allow() const {
    const LimiterState state = loadState();
    const double now = m_clock();
    const QString today = m_today();
    if (state.pausedUntilDate == today)
        return {false, QStringLiteral("paused_by_circuit_breaker")};
    if (state.count >= m_cfg.dailyCap)
        return {false, QStringLiteral("daily_cap_reached")};
    if ((now - state.lastRequest) < static_cast<double>(m_cfg.minRequestIntervalSeconds))
        return {false, QStringLiteral("min_request_interval_cooldown")};
    if ((now - state.lastTrigger) < m_cfg.cooldownMinutes * 60.0)
        return {false, QStringLiteral("cooldown_active")};
    return {true, QStringLiteral("ok")};
}

std::pair<bool, QString> ProactiveLimiter::tryAcquire() {
    const auto [ok, reason] = allow();
    if (!ok)
        return {ok, reason};
    LimiterState state = loadState();
    state.lastRequest = m_clock();
    saveState(state);
    return {ok, reason};
}

void ProactiveLimiter::recordAttempt() {
    LimiterState state = loadState();
    state.lastRequest = m_clock();
    saveState(state);
}

bool ProactiveLimiter::consumeBudget() {
    LimiterState state = loadState();
    if (state.count >= m_cfg.dailyCap)
        return false;
    state.count += 1;
    state.lastRequest = m_clock();
    return saveState(state);
}

void ProactiveLimiter::recordSuccess() {
    LimiterState state = loadState();
    const double now = m_clock();
    state.lastTrigger = now;
    state.lastRequest = now;
    state.consecutiveFailures = 0;
    saveState(state);
}

bool ProactiveLimiter::recordFailure() {
    LimiterState state = loadState();
    state.lastRequest = m_clock();
    state.consecutiveFailures += 1;
    bool tripped = false;
    if (state.consecutiveFailures >= 3) {
        state.pausedUntilDate = m_today();
        tripped = true;
    }
    saveState(state);
    return tripped;
}

// ── ProactiveMemory ───────────────────────────────────────────────────────

ProactiveMemory::ProactiveMemory(const QString &path, ClockFn clock, int maxEntries)
    : m_path(path), m_clock(clock ? std::move(clock) : defaultClock),
      m_maxEntries(qMax(1, maxEntries)) {}

QList<MemoryEntry> ProactiveMemory::load() const {
    static QRecursiveMutex mutex;
    QMutexLocker locker(&mutex);
    QList<MemoryEntry> entries;
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly))
        return entries;  // 文件不存在或读不到：降级口径按空列表
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (!doc.isObject())
        return entries;
    const QJsonArray array = doc.object().value(QStringLiteral("entries")).toArray();
    for (const QJsonValue &item : array) {
        if (!item.isObject())
            continue;
        const QJsonObject obj = item.toObject();
        MemoryEntry entry;
        entry.ts = obj.value(QStringLiteral("ts")).toDouble();
        entry.process = obj.value(QStringLiteral("process")).toString();
        entry.activity = obj.value(QStringLiteral("activity")).toString();
        entries.append(entry);
    }
    return entries;
}

std::optional<MemoryEntry> ProactiveMemory::latestStrict() const {
    static QRecursiveMutex mutex;
    QMutexLocker locker(&mutex);
    const QFileInfo info(m_path);
    if (!info.exists())
        return MemoryEntry{};  // 「没有记忆」是事实，返回空条目而非读不到
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;  // 存在但读不到：未知
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (!doc.isObject())
        return MemoryEntry{};  // 内容损坏 = 盘上就是这个内容：按空处理
    const QJsonArray array = doc.object().value(QStringLiteral("entries")).toArray();
    if (array.isEmpty() || !array.at(0).isObject())
        return MemoryEntry{};
    const QJsonObject obj = array.at(0).toObject();
    MemoryEntry entry;
    entry.ts = obj.value(QStringLiteral("ts")).toDouble();
    entry.process = obj.value(QStringLiteral("process")).toString();
    entry.activity = obj.value(QStringLiteral("activity")).toString();
    return entry;
}

bool ProactiveMemory::record(const QString &process, const QString &activity) {
    static QRecursiveMutex mutex;
    QMutexLocker locker(&mutex);
    // 读改写链必须区分「读不到」（放弃修改）与「没有条目」（可写）
    const std::optional<MemoryEntry> latest = latestStrict();
    if (!latest.has_value())
        return false;
    QList<MemoryEntry> entries = load();
    MemoryEntry item;
    item.ts = m_clock();
    item.process = process.trimmed();
    item.activity = activity.trimmed();
    entries.insert(0, item);
    while (entries.size() > m_maxEntries)
        entries.removeLast();
    QJsonArray array;
    for (const MemoryEntry &entry : entries) {
        array.append(QJsonObject{{QStringLiteral("ts"), entry.ts},
                                 {QStringLiteral("process"), entry.process},
                                 {QStringLiteral("activity"), entry.activity}});
    }
    QDir().mkpath(QFileInfo(m_path).path());
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(QJsonObject{{QStringLiteral("entries"), array}})
                   .toJson(QJsonDocument::Indented));
    return file.commit();
}

bool ProactiveMemory::clear() {
    static QRecursiveMutex mutex;
    QMutexLocker locker(&mutex);
    QFile file(m_path);
    if (!file.exists())
        return true;  // 目标状态已达成
    return QFile::remove(m_path);
}

}  // namespace proactive
}  // namespace pet
