#pragma once

#include <QByteArray>
#include <QList>
#include <QMetaType>
#include <QObject>
#include <QPair>
#include <QString>
#include <QStringList>

class QNetworkAccessManager;
class QTimer;
class QWebSocket;

namespace pet {

/// 本地 edge 语音合成选项（M3b-2）：音色 / 语速 / 音调。
/// 配置键沿用旧 Python 版 `voice_chime_voice` / `voice_chime_rate` / `voice_chime_pitch`。
struct EdgeTtsOptions {
    QString voice = QStringLiteral("zh-CN-XiaoxiaoNeural");
    int rate = 0;   ///< 语速偏移（%），-100..100
    int pitch = 0;  ///< 音调偏移（Hz），-50..50
    /// 覆盖服务地址（仅测试 / 自建反代用；空 = 微软官方 WSS）。
    QString endpoint;
};

/// 一次 edge 合成结论（M3b-2）。
struct EdgeTtsResult {
    enum class Kind { Audio, Failed };
    Kind kind = Kind::Failed;
    QString audioPath;   ///< Kind::Audio 时落盘路径（<cacheDir>/edge-<key>.mp3）
    QString message;     ///< 给用户看的一句（Failed）
    QString category;    ///< 失败归类（连不上 / 没返回音频 / 请求超时 / 写入失败）
    QString voice;       ///< 实际出声的音色
    bool cached = false; ///< 本地缓存命中
    bool fallbackVoice = false; ///< 主音色失败后改用了默认音色
    int attempts = 0;    ///< 实际连接尝试次数
};

/// 本地 edge 语音合成兜底（M3b-2）：免 Key 的微软在线音色，DSH 语音不可用时由
/// `VoiceChannel::setFallbackSynth()` 触发。
///
/// 协议口径移植自 Python `edge_tts` 7.3.1（`.venv/Lib/site-packages/edge_tts/`）：
/// - WSS `.../edge/v1?TrustedClientToken=...&ConnectionId=<32hex>&Sec-MS-GEC=<token>&Sec-MS-GEC-Version=2-143.0.3650.75`；
/// - Sec-MS-GEC v2 = `<16 hex>-<64 hex>`（CS64 + 改造 SHA-256，逐行移植自 `drm.py`，
///   单测用 Python 生成的时间戳向量锁定）；
/// - 文本帧 1 `Path:speech.config`（JSON，输出 `audio-24khz-48kbitrate-mono-mp3`），
///   文本帧 2 `Path:ssml`（`<speak><voice><prosody>`）；
/// - 二进制帧前 2 字节大端头长（含这 2 字节本身）→ 头里 `Path:audio`、
///   `Content-Type: audio/mpeg`，其后为 mp3；文本帧 `Path:turn.end` 结束一轮；
/// - 无音频 / 音频不可播一律显式失败；长文本按 4096 字节 SSML 上限分片多轮合成后拼接；
/// - **直连**：`QWebSocket::setProxy(QNetworkProxy::NoProxy)`，绕开本机系统代理
///   （旧 Python 版在本机被系统代理拦了 32 次的历史坑）；
/// - 重试：每个候选音色 2 次、间隔 1.5s（测试可调）；主音色失败后退默认音色；
/// - 缓存：`<cacheDir>/edge-<sha256>.mp3`（键 = 音色|语速|音调|文本），命中不再联网。
class EdgeTts : public QObject {
    Q_OBJECT

public:
    explicit EdgeTts(QObject *parent = nullptr);
    ~EdgeTts() override;

    void setOptions(const EdgeTtsOptions &options);
    EdgeTtsOptions options() const { return m_options; }
    bool isBusy() const { return m_phase != Phase::Idle; }

    /// 开始合成一句；忙 / 空文本返回 false（不产生信号）。
    /// 结果（成功 / 失败）一律经 `finished` 信号异步回传一次。
    bool synthesize(const QString &text, const QString &cacheDir);

    /// 取消在飞合成（不发 finished、不算故障）。
    void cancel();

    /// 测试用：每个候选音色的重试次数（默认 2）与重试间隔（默认 1500ms）。
    void setRetryPolicy(int times, int delayMs);

    static QString defaultVoice();
    /// 内置音色表（id, 中文标签），与旧 Python `pet/tts/edge.py` 的 VOICE_OPTIONS 同口径。
    static QList<QPair<QString, QString>> voiceOptions();
    static QStringList builtinVoiceIds();
    /// 在线音色表下架校验（M4-T77，旧版 edge.py::preflight）：拿到在线表后若请求音色
    /// 已不在表内，返回默认音色并给出中文说明；无在线表时不误判（保留内置表口径）。
    static QString resolveDeprecatedVoice(const QString &voice,
                                          const QStringList &onlineVoices,
                                          QString *note = nullptr);
    /// 注入/读取在线音色表（异步刷新结果与单测入口）。
    void setOnlineVoices(const QStringList &voices);
    QStringList onlineVoices() const { return m_onlineVoices; }
    QString lastVoiceNote() const { return m_lastVoiceNote; }
    /// 后台刷新微软在线音色表（TTL 6h；失败静默沿用内置表，不阻塞合成）。
    void refreshVoiceList();
    static QString normalizeVoice(const QString &voice);
    static QString rateArg(int rate);
    static QString pitchArg(int pitch);
    /// 去掉服务端不支持的不可见控制字符（0-8 / 11-12 / 14-31 → 空格；Tab/LF/CR 保留）。
    static QString cleanText(const QString &text);
    static QString escapeXml(const QString &text);
    /// 清洗 + 转义后按 SSML 单帧上限（默认 4096 字节）切片；实体不拆、UTF-8 不拆。
    static QStringList splitForSsml(const QString &text, int maxBytes = 4096);
    static QString buildSsml(const QString &text, const QString &voice, int rate, int pitch);
    static QString buildSsmlEscaped(const QString &escapedText, const QString &voice, int rate,
                                    int pitch);
    static QString buildCommandRequest(const QString &timestamp);
    static QString buildSsmlRequest(const QString &requestId, const QString &timestamp,
                                    const QString &ssml);
    /// JavaScript 风格 UTC 时间串（与 edge_tts `date_to_string()` 逐字同格式）。
    static QString timestampText();
    /// Sec-MS-GEC v2 令牌（与 edge_tts `generate_sec_ms_gec_v2(unix_timestamp)` 同值）。
    static QString generateSecMsGec(qint64 unixSeconds);
    static QString cacheKey(const QString &text, const EdgeTtsOptions &options);
    static QString defaultEndpoint();

signals:
    void finished(const pet::EdgeTtsResult &result);

private slots:
    void onConnected();
    void onDisconnected();
    void onTextMessage(const QString &message);
    void onBinaryMessage(const QByteArray &message);
    void onSocketError();
    void onAttemptTimeout();
    void onRetryTimer();

private:
    enum class Phase { Idle, Connecting, Streaming, Retrying, Finishing };

    void startAttempt();
    void finishChunk();
    void attemptFailed(const QString &message, const QString &category, bool retryable = true);
    /// 按旧版 tts_diagnostics::describe_failure 分类人话并记诊断状态（C16）。
    void attemptFailedClassified(const QString &errorType, int httpStatus,
                                 const QString &detail, const QString &category,
                                 bool retryable = true);
    void failFinal(const QString &message, const QString &category);
    void deliverLater(const EdgeTtsResult &result);
    void closeSocket();
    void stopTimers();
    QString buildUrl() const;
    QString currentVoice() const;

    EdgeTtsOptions m_options;
    EdgeTtsOptions m_active;  ///< 本次合成快照（设置页中途改动不影响在飞请求）
    QWebSocket *m_socket = nullptr;
    QTimer *m_attemptTimer = nullptr;
    QTimer *m_retryTimer = nullptr;
    Phase m_phase = Phase::Idle;
    quint64 m_generation = 0;
    QString m_text;        ///< 本次合成文本（trim 后；缓存键用）
    QString m_cacheDir;
    QStringList m_chunks;  ///< 已转义的 SSML 分片
    int m_chunkIndex = 0;
    QByteArray m_audio;
    bool m_chunkAudio = false;
    QStringList m_candidates;
    int m_candidateIndex = 0;
    int m_attempt = 1;
    int m_totalAttempts = 0;
    int m_retryTimes = 2;
    int m_retryDelayMs = 1500;
    QString m_lastError;
    QString m_lastCategory;
    QString m_lastErrorType = QStringLiteral("WebSocketError");
    int m_lastHttpStatus = 0;
    bool m_proxyUsed = false;
    QStringList m_onlineVoices;
    qint64 m_onlineVoicesFetchedAt = 0;
    QNetworkAccessManager *m_voiceListNam = nullptr;
    QString m_lastVoiceNote;
};

}  // namespace pet

Q_DECLARE_METATYPE(pet::EdgeTtsResult)
