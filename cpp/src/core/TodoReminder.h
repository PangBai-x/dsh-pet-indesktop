#pragma once

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>

class QJsonArray;

namespace pet::todo {

/// 待办提醒（M4-T12c，4.4.107）：逐项移植旧版 `pet/todo/reminder.py` 纯逻辑与
/// 存储——条目清洗钳制、lead/due 两档触发（宽限窗内触发盖戳、出窗静默盖戳、
/// once 过期自动归档、daily 的昨天/今天/明天三选一跨日口径）、下一条摘要。
/// 零网络、零 GUI；调度在 AppController 的 30s QTimer 上（对齐旧版 tick）。

inline constexpr int kTodoItemsLimit = 100;
inline constexpr int kTodoTitleLimit = 80;
inline constexpr int kDefaultGraceMinutes = 10;
inline const QString kDefaultTodoTime = QStringLiteral("09:00");

/// 一条待办条目（存储形状与旧版 todo_items.json 同形）。
struct TodoItem {
    QString id;
    QString title;
    QString kind = QStringLiteral("once");  // "once" / "daily"
    QString time = kDefaultTodoTime;        // HH:MM
    QString date;                           // once 的 YYYY-MM-DD；daily 恒空
    bool enabled = true;
    QString firedLeadSlot;  // 已触发盖戳（空 = 未盖）
    QString firedDueSlot;

    QJsonObject toJson() const;
};

/// 一次到点触发。
struct TodoFire {
    QString id;
    QString title;
    QString time;
    QString phase;  // "lead" / "due"
};

/// 偏好（来自 Config：todo_reminder_enabled / todo_reminder_lead_minutes）。
struct TodoPrefs {
    bool enabled = true;
    int leadMinutes = 0;
};

/// 归一化 HH:MM；接受单位数小时（9:05 → 09:05），非法返回空串。
QString normalizeHhmm(const QString &value);
/// 归一化 YYYY-MM-DD；非法返回空串。
QString normalizeIsoDate(const QString &value);
/// 构造一条新待办（非法字段按默认值钳制；once 缺日期用今天）。
TodoItem newTodoItem(const QString &title, const QString &kind, const QString &timeText,
                     const QString &dateText = {});
/// 清洗条目列表：空标题丢弃、字段钳制、id 去重（冲突重生成）、上限 100。
QList<TodoItem> cleanTodoItems(const QJsonArray &value);

/// 推进触发状态：返回 `(fires, 新条目列表)`。
/// - 总开关关闭时原样返回（旧版口径）；
/// - 触发窗口 `[触发时刻, +grace]` 内产生 fire 并盖戳；出窗静默盖戳；
/// - once 条目过 due+grace 自动归档（enabled=false）。
std::pair<QList<TodoFire>, QList<TodoItem>>
advanceTodoState(const QList<TodoItem> &items, const TodoPrefs &prefs,
                 const QDateTime &now, int graceMinutes = kDefaultGraceMinutes);

/// 到点提醒的展示文案（气泡与语音共用一个 builder）。
QString fireText(const TodoFire &fire);
/// 下一条未触发待办的人类可读摘要；无则空串（旧版口径：每天/今天/明天/M月D日）。
QString summarizeNext(const QList<TodoItem> &items, const QDateTime &now);

/// 条目列表 → JSON 数组（面板保存 / 清洗管道用）。
QJsonArray itemsToJson(const QList<TodoItem> &items);

/// 条目文件路径：`todo_items[-<instance_id>].json`（config 目录下）。
QString todoItemsPath(const QString &configDir, const QString &instanceId = {});

/// todo_items.json 的读写：读侧清洗容错，写侧 QSaveFile 原子替换。
class TodoStore {
public:
    explicit TodoStore(const QString &path) : m_path(path) {}
    QList<TodoItem> load() const;
    bool save(const QList<TodoItem> &items) const;
    QString path() const { return m_path; }

private:
    QString m_path;
};

}  // namespace pet::todo
