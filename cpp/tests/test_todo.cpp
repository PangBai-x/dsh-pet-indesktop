#include <QtTest>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>

#include "core/Config.h"
#include "core/TodoReminder.h"

using namespace pet::todo;

namespace {

QDateTime at(const QString &iso) {
    return QDateTime::fromString(iso, QStringLiteral("yyyy-MM-ddTHH:mm"));
}

TodoItem makeItem(const QString &title, const QString &kind, const QString &time,
                  const QString &date = QString()) {
    return newTodoItem(title, kind, time, date);
}

}  // namespace

class TestTodo : public QObject {
    Q_OBJECT

private slots:
    void normalizeFields();
    void cleanAndClamp();
    void onceDueFiresAndArchives();
    void dailySameDayFire();
    void dailyLeadWindow();
    void dailyCrossMidnightGrace();
    void disabledPrefsReturnAsIs();
    void fireTextAndSummary();
    void storeRoundTrip();
    void configRoundTrip();
};

void TestTodo::normalizeFields() {
    QCOMPARE(normalizeHhmm(QStringLiteral("9:05")), QStringLiteral("09:05"));
    QCOMPARE(normalizeHhmm(QStringLiteral("12:00")), QStringLiteral("12:00"));
    QCOMPARE(normalizeHhmm(QStringLiteral("24:00")), QString());
    QCOMPARE(normalizeHhmm(QStringLiteral("abc")), QString());
    QCOMPARE(normalizeIsoDate(QStringLiteral("2026-01-02")), QStringLiteral("2026-01-02"));
    QCOMPARE(normalizeIsoDate(QStringLiteral("2026-13-02")), QString());
    const TodoItem item = newTodoItem(QStringLiteral("  喝水  "),
                                      QStringLiteral("weird"),
                                      QStringLiteral("9:05"));
    QCOMPARE(item.title, QStringLiteral("喝水"));
    QCOMPARE(item.kind, QStringLiteral("once"));  // 非法 kind 钳 once
    QCOMPARE(item.time, QStringLiteral("09:05"));
    QCOMPARE(item.date, QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd")));
    QVERIFY(!item.id.isEmpty());
    const TodoItem daily = newTodoItem(QStringLiteral("通勤"), QStringLiteral("daily"),
                                       QStringLiteral("08:00"));
    QVERIFY(daily.date.isEmpty());
}

void TestTodo::cleanAndClamp() {
    QJsonArray array;
    array.append(QJsonObject{{QStringLiteral("title"), QStringLiteral("A")},
                             {QStringLiteral("kind"), QStringLiteral("daily")},
                             {QStringLiteral("time"), QStringLiteral("7:5")}});  // 7:5 非法 → 默认
    array.append(QJsonObject{{QStringLiteral("title"), QString()}});            // 空标题丢弃
    array.append(QJsonObject{{QStringLiteral("title"), QStringLiteral("B")},
                             {QStringLiteral("id"), QStringLiteral("dup")},
                             {QStringLiteral("enabled"), false}});
    array.append(QJsonObject{{QStringLiteral("title"), QStringLiteral("C")},
                             {QStringLiteral("id"), QStringLiteral("dup")}});   // id 冲突重生成
    const QList<TodoItem> items = cleanTodoItems(array);
    QCOMPARE(items.size(), 3);
    QCOMPARE(items[0].time, kDefaultTodoTime);
    QVERIFY(!items[0].enabled != true);  // 默认启用
    QVERIFY(!items[1].enabled);
    QCOMPARE(items[1].id, QStringLiteral("dup"));
    QVERIFY(items[2].id != QStringLiteral("dup"));
    QVERIFY(!items[2].id.isEmpty());
}

void TestTodo::onceDueFiresAndArchives() {
    const TodoItem item = makeItem(QStringLiteral("开会"), QStringLiteral("once"),
                                   QStringLiteral("10:00"), QStringLiteral("2026-03-05"));
    QList<TodoItem> items{item};
    // 到点前 1 分钟：lead（提前 5 分钟）已到
    auto [fires1, items1] =
        advanceTodoState(items, {true, 5}, at(QStringLiteral("2026-03-05T09:56")));
    QCOMPARE(fires1.size(), 1);
    QCOMPARE(fires1.first().phase, QStringLiteral("lead"));
    // 同一档盖戳后不重发
    auto [fires2, items2] =
        advanceTodoState(items1, {true, 5}, at(QStringLiteral("2026-03-05T09:58")));
    QCOMPARE(fires2.size(), 0);
    // 正点档
    auto [fires3, items3] =
        advanceTodoState(items2, {true, 5}, at(QStringLiteral("2026-03-05T10:01")));
    QCOMPARE(fires3.size(), 1);
    QCOMPARE(fires3.first().phase, QStringLiteral("due"));
    // 过 due+grace 自动归档
    auto [fires4, items4] =
        advanceTodoState(items3, {true, 5}, at(QStringLiteral("2026-03-05T10:20")));
    QCOMPARE(fires4.size(), 0);
    QVERIFY(!items4.first().enabled);
}

void TestTodo::dailySameDayFire() {
    const TodoItem item = makeItem(QStringLiteral("站立活动"), QStringLiteral("daily"),
                                   QStringLiteral("15:00"));
    QList<TodoItem> items{item};
    auto [fires, newItems] =
        advanceTodoState(items, {true, 0}, at(QStringLiteral("2026-03-05T15:01")));
    QCOMPARE(fires.size(), 1);
    QCOMPARE(fires.first().phase, QStringLiteral("due"));
    // 盖戳后当天不再发
    auto [fires2, newItems2] =
        advanceTodoState(newItems, {true, 0}, at(QStringLiteral("2026-03-05T15:30")));
    QCOMPARE(fires2.size(), 0);
    // 次日再次触发（daily 不归档）
    auto [fires3, newItems3] =
        advanceTodoState(newItems2, {true, 0}, at(QStringLiteral("2026-03-06T15:01")));
    QCOMPARE(fires3.size(), 1);
    QVERIFY(newItems3.first().enabled);
}

void TestTodo::dailyLeadWindow() {
    const TodoItem item = makeItem(QStringLiteral("接水"), QStringLiteral("daily"),
                                   QStringLiteral("23:59"));
    QList<TodoItem> items{item};
    // 提前 5 分钟：23:55 触发 lead（今天那次）
    auto [fires, newItems] =
        advanceTodoState(items, {true, 5}, at(QStringLiteral("2026-03-05T23:55")));
    QCOMPARE(fires.size(), 1);
    QCOMPARE(fires.first().phase, QStringLiteral("lead"));
    // 23:57 已过 lead、今天正点档未到：不再触发（今天正点档未到不提前盖 due 戳）
    auto [fires2, newItems2] =
        advanceTodoState(newItems, {true, 5}, at(QStringLiteral("2026-03-05T23:57")));
    QCOMPARE(fires2.size(), 0);
}

void TestTodo::dailyCrossMidnightGrace() {
    const TodoItem item = makeItem(QStringLiteral("关窗"), QStringLiteral("daily"),
                                   QStringLiteral("23:59"));
    QList<TodoItem> items{item};
    // 23:59 睡着，00:00 醒来（昨天那次仍在宽限窗内）：补发 due
    auto [fires, newItems] =
        advanceTodoState(items, {true, 0}, at(QStringLiteral("2026-03-06T00:00")));
    QCOMPARE(fires.size(), 1);
    QCOMPARE(fires.first().phase, QStringLiteral("due"));
    QVERIFY(!newItems.first().firedDueSlot.isEmpty());
    // 出窗（> grace 10 分钟）：静默盖戳不发。daily 00:10 在 00:25 推进：
    // _daily_due 判今天 00:10 那次（昨天已出窗、明天提前档未到），已过宽限窗 → 盖戳不发
    const TodoItem late = makeItem(QStringLiteral("锁门"), QStringLiteral("daily"),
                                   QStringLiteral("00:10"));
    auto [fires2, newItems2] =
        advanceTodoState(QList<TodoItem>{late}, {true, 0},
                         at(QStringLiteral("2026-03-06T00:25")));
    QCOMPARE(fires2.size(), 0);
    QVERIFY(!newItems2.first().firedDueSlot.isEmpty());
    // 出窗后的下一次 tick 不重发（已盖今天那次的戳）
    auto [fires3, newItems3] =
        advanceTodoState(newItems2, {true, 0}, at(QStringLiteral("2026-03-06T00:30")));
    QCOMPARE(fires3.size(), 0);
    QCOMPARE(newItems3.first().firedDueSlot,
             QStringLiteral("2026-03-06T00:10#due"));
}

void TestTodo::disabledPrefsReturnAsIs() {
    const TodoItem item = makeItem(QStringLiteral("X"), QStringLiteral("once"),
                                   QStringLiteral("09:00"), QStringLiteral("2026-03-05"));
    QList<TodoItem> items{item};
    auto [fires, newItems] =
        advanceTodoState(items, {false, 5}, at(QStringLiteral("2026-03-05T12:00")));
    QVERIFY(fires.isEmpty());
    QCOMPARE(newItems.size(), 1);
    QVERIFY(newItems.first().enabled);
}

void TestTodo::fireTextAndSummary() {
    QCOMPARE(fireText({QStringLiteral("id"), QStringLiteral("提交周报"),
                       QStringLiteral("09:30"), QStringLiteral("due")}),
             QStringLiteral("⏰ 待办提醒：提交周报（09:30）"));
    // 下一条：今天之后的 daily
    const TodoItem daily = makeItem(QStringLiteral("晨会"), QStringLiteral("daily"),
                                    QStringLiteral("09:00"));
    const TodoItem once = makeItem(QStringLiteral("取快递"), QStringLiteral("once"),
                                   QStringLiteral("18:00"), QStringLiteral("2026-03-06"));
    // now=08:00：daily 今天 09:00 未到 → 「每天」开头（旧版口径：下次就在今天）
    const QDateTime now = at(QStringLiteral("2026-03-05T08:00"));
    QCOMPARE(summarizeNext({daily, once}, now), QStringLiteral("每天 09:00 晨会"));
    // daily 当天已过（10:30）：顺延次日；明天 09:00 晨会 < 明天 18:00 取快递
    const QDateTime now2 = at(QStringLiteral("2026-03-05T10:30"));
    QCOMPARE(summarizeNext({daily, once}, now2), QStringLiteral("明天 09:00 晨会"));
    // 只剩 once：明天 18:00 取快递
    QCOMPARE(summarizeNext({once}, now2), QStringLiteral("明天 18:00 取快递"));
    // 空列表 → 空
    QVERIFY(summarizeNext({}, now).isEmpty());
}

void TestTodo::storeRoundTrip() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString path = todoItemsPath(tmp.path());
    QCOMPARE(QFileInfo(path).fileName(), QStringLiteral("todo_items.json"));
    QCOMPARE(QFileInfo(todoItemsPath(tmp.path(), QStringLiteral("slot1"))).fileName(),
             QStringLiteral("todo_items-slot1.json"));
    TodoStore store(path);
    QList<TodoItem> items{
        makeItem(QStringLiteral("A"), QStringLiteral("daily"), QStringLiteral("07:30")),
        makeItem(QStringLiteral("B"), QStringLiteral("once"), QStringLiteral("22:00"),
                 QStringLiteral("2026-04-01"))};
    items[1].firedDueSlot = QStringLiteral("2026-04-01T22:00#due");
    QVERIFY(store.save(items));
    const QList<TodoItem> loaded = store.load();
    QCOMPARE(loaded.size(), 2);
    QCOMPARE(loaded[0].time, QStringLiteral("07:30"));
    QCOMPARE(loaded[1].firedDueSlot, QStringLiteral("2026-04-01T22:00#due"));
    QVERIFY(loaded[1].enabled);
}

void TestTodo::configRoundTrip() {
    QJsonObject root{{QStringLiteral("todo_reminder_enabled"), false},
                     {QStringLiteral("todo_reminder_lead_minutes"), 999},
                     {QStringLiteral("todo_reminder_speak"), true}};
    const pet::Config cfg = pet::Config::fromJson(root);
    QVERIFY(!cfg.todoReminderEnabled);
    QCOMPARE(cfg.todoReminderLeadMinutes, 60);  // 越界夹 60
    QVERIFY(cfg.todoReminderSpeak);
    QCOMPARE(pet::Config::fromJson(QJsonObject()).todoReminderEnabled, true);
    QCOMPARE(pet::Config::fromJson(QJsonObject()).todoReminderLeadMinutes, 5);
    QCOMPARE(pet::Config::fromJson(QJsonObject()).todoReminderSpeak, false);
}

QTEST_MAIN(TestTodo)
#include "test_todo.moc"
