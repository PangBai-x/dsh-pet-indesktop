#include "core/TodoReminder.h"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTime>
#include <QUuid>

namespace pet::todo {

namespace {

bool validHhmm(const QString &text) {
    // ^([01]?\d|2[0-3]):([0-5]\d)$
    const int colon = text.indexOf(QLatin1Char(':'));
    if (colon <= 0 || colon + 1 >= text.length())
        return false;
    const QString hour = text.left(colon);
    const QString minute = text.mid(colon + 1);
    if (minute.length() != 2)
        return false;
    bool hourOk = false, minuteOk = false;
    const int h = hour.toInt(&hourOk);
    const int m = minute.toInt(&minuteOk);
    return hourOk && minuteOk && h >= 0 && h <= 23 && m >= 0 && m <= 59;
}

// daily 该判哪一次 occurrence：默认「今天」那次，两个跨日例外（旧版 _daily_due 注释）。
QDateTime dailyDue(const QDateTime &now, int hour, int minute, int leadMinutes,
                   int graceMinutes) {
    const QDate today(now.date());
    const QDateTime base(today, QTime(hour, minute));
    const QDateTime yesterday = base.addDays(-1);
    const qint64 graceMs = qint64(graceMinutes) * 60 * 1000;
    if (now <= yesterday.addMSecs(graceMs))
        return yesterday;
    if (base <= now) {
        const QDateTime tomorrow = base.addDays(1);
        const QDateTime firstTomorrow =
            leadMinutes > 0 ? tomorrow.addSecs(-leadMinutes * 60) : tomorrow;
        if (now >= firstTomorrow)
            return tomorrow;
    }
    return base;
}

QString slotKey(const QDateTime &fireDt, const QString &timeText, const QString &phase) {
    return QStringLiteral("%1T%2#%3")
        .arg(fireDt.date().toString(QStringLiteral("yyyy-MM-dd")), timeText, phase);
}

}  // namespace

QString normalizeHhmm(const QString &value) {
    const QString text = value.trimmed();
    const int colon = text.indexOf(QLatin1Char(':'));
    if (colon <= 0 || colon + 1 >= text.length())
        return {};
    const QString hour = text.left(colon);
    const QString minute = text.mid(colon + 1);
    if (!validHhmm(hour + QLatin1Char(':') + minute))
        return {};
    return QStringLiteral("%1:%2")
        .arg(hour.toInt(), 2, 10, QLatin1Char('0'))
        .arg(minute);
}

QString normalizeIsoDate(const QString &value) {
    const QDate date = QDate::fromString(value.trimmed(), QStringLiteral("yyyy-MM-dd"));
    return date.isValid() ? date.toString(QStringLiteral("yyyy-MM-dd")) : QString();
}

QJsonObject TodoItem::toJson() const {
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), id);
    obj.insert(QStringLiteral("title"), title);
    obj.insert(QStringLiteral("kind"), kind);
    obj.insert(QStringLiteral("time"), time);
    obj.insert(QStringLiteral("date"), date);
    obj.insert(QStringLiteral("enabled"), enabled);
    if (!firedLeadSlot.isEmpty())
        obj.insert(QStringLiteral("fired_lead_slot"), firedLeadSlot);
    if (!firedDueSlot.isEmpty())
        obj.insert(QStringLiteral("fired_due_slot"), firedDueSlot);
    return obj;
}

TodoItem newTodoItem(const QString &title, const QString &kind, const QString &timeText,
                     const QString &dateText) {
    TodoItem item;
    item.id = QUuid::createUuid().toString(QUuid::Id128).remove(QLatin1Char('{'))
                  .remove(QLatin1Char('}'))
                  .left(32);
    item.title = title.trimmed().left(kTodoTitleLimit);
    item.kind = (kind == QLatin1String("daily")) ? QStringLiteral("daily")
                                                 : QStringLiteral("once");
    item.time = normalizeHhmm(timeText).isEmpty() ? kDefaultTodoTime
                                                  : normalizeHhmm(timeText);
    item.enabled = true;
    if (item.kind == QLatin1String("once")) {
        item.date = normalizeIsoDate(dateText);
        if (item.date.isEmpty())
            item.date = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
    }
    return item;
}

QList<TodoItem> cleanTodoItems(const QJsonArray &value) {
    QList<TodoItem> items;
    QStringList seenIds;
    const int limit = qMin<int>(value.size(), kTodoItemsLimit);
    for (int index = 0; index < limit; ++index) {
        const QJsonObject raw = value.at(index).toObject();
        if (raw.isEmpty())
            continue;
        TodoItem item = newTodoItem(raw.value(QStringLiteral("title")).toString(),
                                    raw.value(QStringLiteral("kind")).toString(),
                                    raw.value(QStringLiteral("time")).toString(),
                                    raw.value(QStringLiteral("date")).toString());
        if (item.title.isEmpty())
            continue;
        QString id = raw.value(QStringLiteral("id")).toString().trimmed().left(64);
        item.id = id.isEmpty() ? item.id : id;
        if (seenIds.contains(item.id))
            item.id = QUuid::createUuid().toString(QUuid::Id128)
                          .remove(QLatin1Char('{'))
                          .remove(QLatin1Char('}'))
                          .left(32);
        seenIds.append(item.id);
        if (raw.value(QStringLiteral("enabled")).isBool())
            item.enabled = raw.value(QStringLiteral("enabled")).toBool();
        for (const char *key : {"fired_lead_slot", "fired_due_slot"}) {
            const QString slot = raw.value(QLatin1String(key)).toString();
            if (key == QLatin1String("fired_lead_slot"))
                item.firedLeadSlot = slot;
            else
                item.firedDueSlot = slot;
        }
        items.append(item);
    }
    return items;
}

std::pair<QList<TodoFire>, QList<TodoItem>>
advanceTodoState(const QList<TodoItem> &items, const TodoPrefs &prefs,
                 const QDateTime &now, int graceMinutes) {
    QList<TodoFire> fires;
    QList<TodoItem> newItems;
    if (!prefs.enabled)
        return {fires, items};
    const int leadMinutes = qMax(0, prefs.leadMinutes);
    const qint64 graceMs = qint64(qMax(0, graceMinutes)) * 60 * 1000;
    for (const TodoItem &raw : items) {
        TodoItem item = raw;
        if (!item.enabled) {
            newItems.append(item);
            continue;
        }
        const QString timeText = normalizeHhmm(item.time);
        if (timeText.isEmpty()) {
            newItems.append(item);
            continue;
        }
        const int hour = timeText.left(2).toInt();
        const int minute = timeText.mid(3).toInt();
        QDateTime leadDt;
        QDateTime dueDt;
        if (item.kind == QLatin1String("daily")) {
            dueDt = dailyDue(now, hour, minute, leadMinutes, graceMinutes);
        } else {
            const QDate day =
                QDate::fromString(normalizeIsoDate(item.date), QStringLiteral("yyyy-MM-dd"));
            if (day.isValid())
                dueDt = QDateTime(day, QTime(hour, minute));
        }
        if (leadMinutes > 0 && !dueDt.isNull())
            leadDt = dueDt.addSecs(-leadMinutes * 60);
        const QDateTime fireDts[] = {leadDt, dueDt};
        const QString phaseNames[] = {QStringLiteral("lead"), QStringLiteral("due")};
        QString *slotKeys[] = {&item.firedLeadSlot, &item.firedDueSlot};
        for (int phaseIndex = 0; phaseIndex < 2; ++phaseIndex) {
            const QDateTime &fireDt = fireDts[phaseIndex];
            if (fireDt.isNull() || now < fireDt)
                continue;
            const QString slot = slotKey(fireDt, timeText, phaseNames[phaseIndex]);
            if (*slotKeys[phaseIndex] == slot)
                continue;
            *slotKeys[phaseIndex] = slot;
            if (now <= fireDt.addMSecs(graceMs)) {
                fires.append({item.id, item.title, item.time, phaseNames[phaseIndex]});
            }
        }
        if (item.kind == QLatin1String("once") && !dueDt.isNull() &&
            now > dueDt.addMSecs(graceMs))
            item.enabled = false;
        newItems.append(item);
    }
    return {fires, newItems};
}

QString fireText(const TodoFire &fire) {
    return QStringLiteral("⏰ 待办提醒：%1（%2）").arg(fire.title, fire.time);
}

QString summarizeNext(const QList<TodoItem> &items, const QDateTime &now) {
    QDateTime bestDue;
    TodoItem best;
    for (const TodoItem &item : items) {
        if (!item.enabled)
            continue;
        const QString timeText = normalizeHhmm(item.time);
        if (timeText.isEmpty())
            continue;
        const int hour = timeText.left(2).toInt();
        const int minute = timeText.mid(3).toInt();
        QDateTime due;
        if (item.kind == QLatin1String("daily")) {
            due = QDateTime(now.date(), QTime(hour, minute));
            if (due <= now)
                due = due.addDays(1);  // 当天那次已过：下一条是次日那次（旧版口径）
        } else {
            const QDate day = QDate::fromString(normalizeIsoDate(item.date),
                                                QStringLiteral("yyyy-MM-dd"));
            if (day.isValid())
                due = QDateTime(day, QTime(hour, minute));
        }
        if (due.isNull() || due <= now)
            continue;
        if (bestDue.isNull() || due < bestDue) {
            bestDue = due;
            best = item;
        }
    }
    if (bestDue.isNull())
        return {};
    const QDate day = bestDue.date();
    if (best.kind == QLatin1String("daily") && day == now.date())
        return QStringLiteral("每天 %1 %2").arg(best.time, best.title);
    QString dayText;
    if (day == now.date())
        dayText = QStringLiteral("今天");
    else if (day == now.date().addDays(1))
        dayText = QStringLiteral("明天");
    else
        dayText = QStringLiteral("%1月%2日").arg(day.month()).arg(day.day());
    return QStringLiteral("%1 %2 %3").arg(dayText, best.time, best.title);
}

QJsonArray itemsToJson(const QList<TodoItem> &items) {
    QJsonArray array;
    for (const TodoItem &item : items)
        array.append(item.toJson());
    return array;
}

QString todoItemsPath(const QString &configDir, const QString &instanceId) {
    const QString name = instanceId.isEmpty()
                             ? QStringLiteral("todo_items.json")
                             : QStringLiteral("todo_items-%1.json").arg(instanceId);
    return QDir(configDir).filePath(name);
}

QList<TodoItem> TodoStore::load() const {
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("version")).toInt() != 1)
        return {};
    return cleanTodoItems(root.value(QStringLiteral("items")).toArray());
}

bool TodoStore::save(const QList<TodoItem> &items) const {
    QJsonArray array;
    for (const TodoItem &item : items)
        array.append(item.toJson());
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("items"), array);
    QDir().mkpath(QFileInfo(m_path).path());
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return file.commit();
}

}  // namespace pet::todo
