#pragma once

#include <QHash>
#include <QMap>
#include <QObject>
#include <QPair>
#include <QTimer>
#include <functional>

#include "core/DshProtocol.h"

namespace pet {

class DshClient;

/// 一条待呈现的 live 回复（仲裁队列元素，M4-T10-6 自旧 Python `pet/live_relay.py`
/// D67/D69 移植）。礼物 P0 > 主人 P1 > 弹幕 P2，同级 FIFO。
struct LiveReplyEvent {
    QString entry;        ///< live:<房>:<窗>
    QString sessionId;
    QString text;
    qint64 seq = 0;
    int priority = 2;     ///< 0=礼物 / 1=主人 / 2=弹幕
    QString sourceLabel;  ///< 礼物·谢礼 / 主人弹幕 / 弹幕·回复
    QString accent;       ///< 分源配色（出厂默认 ∪ 插件 presentation.accents 覆盖）
    bool speak = true;    ///< 插件 live 配置 speak 快照（气泡不受它影响）
};

/// live 桌宠半表达侧：把 DSH 三窗 live 会话的新回复送到桌宠眼前。
///
/// 三条硬口径（§14.3 item5）：
/// - **轮询即在线心跳**：轮询请求自带 `x-pet-client-id`，插件在线门因此恒非空；
///   轮询停 30s 后在线门自动关闭 = 暂停生成，同一机制双向成立。
/// - **聊天窗不动**（红线 6）：live 回复只走头顶气泡，绝不写进本地历史。
/// - **呈现归桌宠、配置归插件**：是否朗读（speak）与呈现样式由插件 live 配置决定
///   （`GET /pet/v1/live/status` 每轮顺带取，fail-soft 保持上次值）。
///
/// 线程模型：C++ DshClient 全异步（QNetworkReply），轮询/仲裁/呈现全在 GUI 线程，
/// 无需 Python 版的 worker 线程；单窗历史串行拉取（DshClient 单 reply 槽）。
class LiveRelay : public QObject {
    Q_OBJECT

public:
    explicit LiveRelay(DshClient *dsh, QObject *parent = nullptr);

    /// 呈现回调（AppController 注入：气泡 + 朗读投喂）；返回前回调内抛错不影响队列。
    std::function<void(const LiveReplyEvent &)> onReply;

    void start();
    void stop();

    /// 消费仲裁队列直到空（GUI 线程）：每条交给 onReply；merge 开时 p2 进合并缓冲
    /// （首条起 singleShot 窗、满 3 条立即冲刷），p0/p1 零特殊处理（D67 行为）。
    void drain();

    int pending() const;

private slots:
    void pollCycle();
    void onLiveStatus(bool speak, bool bubbleMerge, int mergeWindowMs,
                      const QMap<QString, QString> &accents);
    void onOverview(const QList<QPair<QString, QString>> &rows);
    void onHistory(const QString &sessionId, const QList<dsh::HistoryRow> &rows);
    void onRequestFailed(const QString &operation, const QString &message);
    void flushMerge();

private:
    void pollNextWindow();
    void deliver(const LiveReplyEvent &event);
    void bufferMerge(const LiveReplyEvent &event);
    bool mergeEnabled() const;
    void reschedule();

    DshClient *m_dsh = nullptr;
    QTimer m_pollTimer;
    QTimer m_mergeTimer;
    double m_pollSeconds = 3.0;
    double m_backoffMultiplier = 1.0;

    // 呈现面快照（插件 live 配置；初值 = D67 旧行为 + 出厂配色）
    bool m_speak = true;
    bool m_bubbleMerge = false;
    int m_mergeWindowMs = 2000;
    QMap<QString, QString> m_accents = {
        {QStringLiteral("p0"), QStringLiteral("#e8a33d")},
        {QStringLiteral("p1"), QStringLiteral("#6fb7ff")},
        {QStringLiteral("p2"), QStringLiteral("#8fd07a")},
    };

    QHash<QString, qint64> m_cursors;          ///< sessionId → 游标（-1 = 首轮待定位）
    QList<QPair<QString, QString>> m_pendingWindows;  ///< 本轮待拉窗（串行）
    QHash<QString, QString> m_entryBySession;  ///< sessionId → entry
    QHash<QString, int> m_priorityByEntry;     ///< entry → 优先级

    QList<LiveReplyEvent> m_queue;   ///< 仲裁队列（priority 升序 + 到达序 FIFO）
    qint64 m_arrivalSeq = 0;
    QList<LiveReplyEvent> m_mergeBuffer;  ///< p2 合并缓冲（GUI 线程私有）
};

}  // namespace pet
