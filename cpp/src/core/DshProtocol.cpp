#include "core/DshProtocol.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QStringList>

namespace pet::dsh {

namespace {
constexpr int kToolArgsPreviewChars = 120;

QString toolArgsPreview(const QString &args) {
    if (args.size() <= kToolArgsPreviewChars)
        return args;
    return args.left(kToolArgsPreviewChars) + QStringLiteral("…");
}
}  // namespace

QList<SseFrame> SseFrameParser::feed(const QString &chunk) {
    m_buffer += chunk;
    QList<SseFrame> frames;
    while (true) {
        const int lf = m_buffer.indexOf(QStringLiteral("\n\n"));
        const int crlf = m_buffer.indexOf(QStringLiteral("\r\n\r\n"));
        if (lf < 0 && crlf < 0)
            break;
        int pos = 0;
        int sepLen = 2;
        if (crlf >= 0 && (lf < 0 || crlf < lf)) {
            pos = crlf;
            sepLen = 4;
        } else {
            pos = lf;
        }
        const QString raw = m_buffer.left(pos);
        m_buffer.remove(0, pos + sepLen);

        QString event = QStringLiteral("message");
        QStringList dataLines;
        const QStringList lines = raw.split(QLatin1Char('\n'));
        for (const QString &rawLine : lines) {
            QString line = rawLine;
            if (line.endsWith(QLatin1Char('\r')))
                line.chop(1);
            if (line.isEmpty() || line.startsWith(QLatin1Char(':')))
                continue;
            if (line.startsWith(QStringLiteral("event:")))
                event = line.mid(6).trimmed();
            else if (line.startsWith(QStringLiteral("data:")))
                dataLines.append(line.mid(5).trimmed());
        }
        if (dataLines.isEmpty())
            continue;
        frames.append(SseFrame{event, dataLines.join(QLatin1Char('\n'))});
    }
    return frames;
}

MappedEvent mapSseEvent(const QString &event, const QJsonValue &data) {
    const QJsonObject obj = data.isObject() ? data.toObject() : QJsonObject();
    if (event == QLatin1String("token")) {
        const QString text = obj.value(QStringLiteral("text")).toString();
        if (!text.isEmpty())
            return {MappedEvent::Kind::Text, text, QString()};
        return {};
    }
    if (event == QLatin1String("tool") && data.isObject()) {
        const QString phase = obj.value(QStringLiteral("phase")).toString();
        const QString name = obj.value(QStringLiteral("name")).toString();
        const QString callId = obj.value(QStringLiteral("callId")).toString();
        if (phase == QLatin1String("call")) {
            const QString args = obj.value(QStringLiteral("arguments")).toString();
            const QString preview = toolArgsPreview(args);
            QString label = QStringLiteral("🔧 调用工具 ") + name;
            if (!preview.isEmpty())
                label += QStringLiteral("（") + preview + QStringLiteral("）");
            return {MappedEvent::Kind::Activity, label, QStringLiteral("status")};
        }
        if (phase == QLatin1String("result")) {
            QString label = QStringLiteral("🔧 工具返回 ") + (name.isEmpty() ? callId : name);
            if (obj.value(QStringLiteral("isError")).toBool())
                label += QStringLiteral("（失败）");
            return {MappedEvent::Kind::Activity, label, QStringLiteral("status")};
        }
        return {};
    }
    if (event == QLatin1String("done") && data.isObject()) {
        QString reason = obj.value(QStringLiteral("reason")).toString();
        if (reason.isEmpty())
            reason = QStringLiteral("unknown");
        return {MappedEvent::Kind::End, reason, QString()};
    }
    if (event == QLatin1String("error")) {
        if (data.isObject()) {
            const QString code = obj.value(QStringLiteral("code")).toString();
            const QString message = obj.value(QStringLiteral("message")).toString();
            if (!code.isEmpty()) {
                return {MappedEvent::Kind::Fail,
                        QStringLiteral("DSH 后端错误（%1）：%2").arg(code, message), QString()};
            }
            if (!message.isEmpty())
                return {MappedEvent::Kind::Fail, message, QString()};
        }
        return {MappedEvent::Kind::Fail, QStringLiteral("DSH 后端错误"), QString()};
    }
    return {};
}

QList<HistoryRow> parseHistoryMessages(const QJsonObject &body) {
    QList<HistoryRow> rows;
    const QJsonValue messagesValue = body.value(QStringLiteral("messages"));
    if (!messagesValue.isArray())
        return rows;
    const QJsonArray messages = messagesValue.toArray();
    for (const QJsonValue &value : messages) {
        if (!value.isObject())
            continue;
        const QJsonObject row = value.toObject();
        const QString role = row.value(QStringLiteral("role")).toString();
        if (role != QLatin1String("user") && role != QLatin1String("assistant"))
            continue;
        const QString text = row.value(QStringLiteral("text")).toString();
        QStringList placeholders;
        const QJsonValue namesValue = row.value(QStringLiteral("attachmentNames"));
        if (namesValue.isArray()) {
            for (const QJsonValue &nameValue : namesValue.toArray()) {
                const QString name = nameValue.toString();
                if (!name.isEmpty())
                    placeholders.append(QStringLiteral("[图片 %1]").arg(name));
            }
        }
        const QString combined = !text.isEmpty() && !placeholders.isEmpty()
                                     ? text + QLatin1Char('\n') + placeholders.join(QLatin1Char('\n'))
                                     : (text.isEmpty() ? placeholders.join(QLatin1Char('\n')) : text);
        if (combined.isEmpty())
            continue;
        HistoryRow historyRow;
        historyRow.role = role;
        historyRow.text = combined;
        historyRow.time = static_cast<qint64>(row.value(QStringLiteral("time")).toDouble());
        historyRow.seq = row.value(QStringLiteral("seq")).toInt();
        rows.append(historyRow);
    }
    return rows;
}

HistoryPage parseHistoryPage(const QJsonObject &body) {
    HistoryPage page;
    page.rows = parseHistoryMessages(body);
    page.hasMore = body.value(QStringLiteral("hasMore")).toBool(false);
    const QJsonValue nextValue = body.value(QStringLiteral("nextBefore"));
    if (nextValue.isDouble())
        page.nextBefore = static_cast<qint64>(nextValue.toDouble());
    return page;
}

QString normalizeBaseUrl(const QString &raw) {
    QString url = raw.trimmed();
    while (url.endsWith(QLatin1Char('/')))
        url.chop(1);
    if (url.isEmpty())
        return QString::fromLatin1(kDefaultBaseUrl);
    if (url == QLatin1String(kLegacyBaseUrl))
        return QString::fromLatin1(kDefaultBaseUrl);
    return url;
}

QString normalizeEntry(const QString &raw) {
    const QString entry = raw.trimmed().toLower();
    return entry.isEmpty() ? QString::fromLatin1(kDefaultEntry) : entry;
}

QString errorMessageFromHttp(int status, const QString &path, const QString &body,
                             const QString &reason) {
    const QJsonDocument doc = QJsonDocument::fromJson(body.toUtf8());
    QString detail;
    if (doc.isObject()) {
        const QJsonObject error = doc.object().value(QStringLiteral("error")).toObject();
        detail = error.value(QStringLiteral("message")).toString().trimmed();
        if (detail.isEmpty())
            detail = doc.object().value(QStringLiteral("message")).toString().trimmed();
    }
    if (detail.isEmpty())
        detail = body.trimmed().left(300);
    if (detail.isEmpty())
        detail = reason;
    return QStringLiteral("DSH %1 HTTP %2：%3").arg(path).arg(status).arg(detail);
}

}  // namespace pet::dsh
