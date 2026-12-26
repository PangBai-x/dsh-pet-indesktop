#pragma once

#include <QList>
#include <QString>
#include <optional>

namespace pet::ttsdiagnostics {

/// 一次语音失败的人话分类 + 诊断行（移植自旧版 `pet/tts_diagnostics.py::describe_failure`）。
struct Description {
    QString message;     ///< 给用户看的一句（在线语音握手被拒绝（HTTP 403）等）
    QString diagnostic;  ///< 日志诊断：`message; type=... version=... http=... route=...`
};

/// 按 HTTP 状态码 / 异常类型 / 代理路由分类。
/// `errorType` 为 Python 异常风格名（TimeoutError / ProxyError / NoAudioReceived / WebSocketError…）；
/// `httpStatus <= 0` 记 `None`；`proxyUsed` 空 = `unknown`，真 = `system_proxy`，假 = `direct`。
Description describeFailure(const QString &errorType, int httpStatus,
                            std::optional<bool> proxyUsed,
                            const QString &version = QString());

/// 从 Qt 网络错误串里抽 HTTP 状态码（403 / HTTP 404 / status 502 等），抽不到返回 0。
int httpStatusFromError(const QString &errorText);

}  // namespace pet::ttsdiagnostics
