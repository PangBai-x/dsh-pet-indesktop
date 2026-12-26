#include "core/TtsDiagnostics.h"

#include <QRegularExpression>

namespace pet::ttsdiagnostics {

Description describeFailure(const QString &errorType, int httpStatus,
                            std::optional<bool> proxyUsed, const QString &version) {
    const QString type = errorType.trimmed().isEmpty() ? QStringLiteral("RuntimeError")
                                                       : errorType.trimmed();
    const QString message =
        httpStatus == 403
            ? QStringLiteral("在线语音握手被拒绝（HTTP 403）")
            : (type == QLatin1String("TimeoutError")
                   ? QStringLiteral("在线语音连接超时")
                   : (type.contains(QStringLiteral("Proxy"))
                          ? QStringLiteral("在线语音代理连接失败")
                          : (type == QLatin1String("NoAudioReceived")
                                 ? QStringLiteral("在线语音未返回音频")
                                 : (httpStatus > 0
                                        ? QStringLiteral("在线语音连接失败（HTTP %1）")
                                              .arg(httpStatus)
                                        : QStringLiteral("在线语音处理失败（%1）").arg(type)))));
    const QString route = !proxyUsed.has_value()
                              ? QStringLiteral("unknown")
                              : (*proxyUsed ? QStringLiteral("system_proxy")
                                            : QStringLiteral("direct"));
    const QString http = httpStatus > 0 ? QString::number(httpStatus) : QStringLiteral("None");
    Description out;
    out.message = message;
    out.diagnostic = QStringLiteral("%1; type=%2 version=%3 http=%4 route=%5")
                         .arg(message, type, version.isEmpty() ? QStringLiteral("dev") : version,
                              http, route);
    return out;
}

int httpStatusFromError(const QString &errorText) {
    static const QRegularExpression re(
        QStringLiteral("(?:\\bHTTP\\s*|\\bstatus[=:\\s]+|\\()(\\d{3})(?:\\b|\\))"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = re.match(errorText);
    if (match.hasMatch())
        return match.captured(1).toInt();
    if (errorText.contains(QStringLiteral("403"), Qt::CaseInsensitive)
        || errorText.contains(QStringLiteral("forbidden"), Qt::CaseInsensitive))
        return 403;
    return 0;
}

}  // namespace pet::ttsdiagnostics
