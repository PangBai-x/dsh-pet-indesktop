#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QMetaType>
#include <QString>

namespace pet::dsh {

/// DSH 插件 `/pet/v1` 的纯协议工具（SSE 解析、事件映射、历史投影、地址归一化）。
/// 与网络层分离，便于单测固定行为；口径对齐旧 Python 版 `pet/chat/dsh_backend.py`。

struct SseFrame {
    QString event;
    QString data;
};

/// 增量 SSE 帧解析：`event:`/`data:` 行 + 空行成帧；注释行（`: ping`）丢弃；
/// CRLF 容忍；缓冲跨切片保留（网络分块到达是常态）。无 data 的帧不产出。
class SseFrameParser {
public:
    QList<SseFrame> feed(const QString &chunk);
    void reset() { m_buffer.clear(); }

private:
    QString m_buffer;
};

struct MappedEvent {
    enum class Kind { Text, Activity, End, Skip, Fail };
    Kind kind = Kind::Skip;
    QString value;
    QString extra;
};

/// 一帧 SSE → 输出动作：
///   token → Text（正文增量）
///   tool  → Activity（`🔧 调用工具 …` / `🔧 工具返回 …`，extra="status"）
///   done  → End（reason：completed/aborted/error/…）
///   error → Fail（中文错误消息）
///   其余（assistant/message 等非契约事件）→ Skip
MappedEvent mapSseEvent(const QString &event, const QJsonValue &data);

/// 一张待发送图片（M2b-2 附件上传：POST .../attachments → messages.attachments）。
struct ImageAttachment {
    QString name;
    QByteArray data;
};

struct HistoryRow {
    QString role;   ///< "user" | "assistant"
    QString text;
    qint64 time = 0;
    int seq = 0;
};

/// GET /pet/v1/sessions/{id}/messages 响应 → 降序对话行（跳过 tool / 空行；
/// 附件行追加 `[图片 name]` 占位）。
QList<HistoryRow> parseHistoryMessages(const QJsonObject &body);

/// 历史分页元数据（M4-T16，插件 wire.paginateMessages 契约）：`rows` 页内升序；
/// `hasMore` = 还有更早的页；`nextBefore` = 拉更早一页的 before 游标（页首行
/// 的 seq，hasMore 才有意义）。
struct HistoryPage {
    QList<HistoryRow> rows;
    bool hasMore = false;
    qint64 nextBefore = 0;
};

/// GET /pet/v1/sessions/{id}/messages 响应 → 对话行 + 分页元数据
/// （响应体：`{messages, nextBefore, hasMore, counts}`）。
HistoryPage parseHistoryPage(const QJsonObject &body);

/// 连接地址归一化：去空白与末尾 `/`；旧默认 `http://127.0.0.1:3080` 一次性迁移到
/// `http://127.0.0.1:3001`（D78）；空串回默认。
QString normalizeBaseUrl(const QString &raw);
/// 入口归一化：去空白转小写，空串回默认 `pet-ai`。
QString normalizeEntry(const QString &raw);

inline constexpr const char *kDefaultBaseUrl = "http://127.0.0.1:3001";
inline constexpr const char *kLegacyBaseUrl = "http://127.0.0.1:3080";
inline constexpr const char *kDefaultEntry = "pet-ai";

/// HTTP 错误 → 显式中文消息：优先插件 JSON `{ok:false,error:{code,message}}` 的 message。
QString errorMessageFromHttp(int status, const QString &path, const QString &body, const QString &reason);

}  // namespace pet::dsh

Q_DECLARE_METATYPE(pet::dsh::ImageAttachment)
Q_DECLARE_METATYPE(QList<pet::dsh::ImageAttachment>)
Q_DECLARE_METATYPE(pet::dsh::HistoryRow)
Q_DECLARE_METATYPE(QList<pet::dsh::HistoryRow>)
