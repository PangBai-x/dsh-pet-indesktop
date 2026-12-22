#pragma once

#include <QByteArray>
#include <QMetaType>
#include <QObject>
#include <QPointer>
#include <QString>

#include "core/DshClient.h"

class QNetworkAccessManager;
class QNetworkReply;

namespace pet {

/// 一次 TTS 合成的归属：会话优先，入口一直带（插件据此按所属档的 TTS 链与音色念）。
struct TtsScope {
    QString sessionId;
    QString entry;
};

/// 合成结论（M3a）：
/// - Audio：拿到可播放音频（audioPath 已落盘/命中缓存）；
/// - NothingToSpeak：整句都是括号动作、没有可念的话（插件 422，不算失败、不退兜底）；
/// - Refused：插件明确结论「这个档按设置不出声」（403 tts-disabled）——停链、只出文字；
/// - Failed：其余失败（连不上 / 超时 / 502 重试耗尽 / 音频不可播）——可退回本地引擎（M3b）。
struct TtsOutcome {
    enum class Kind { Audio, NothingToSpeak, Refused, Failed };
    Kind kind = Kind::Failed;
    QString audioPath;
    QString key;
    QString ring;
    QString ringName;
    QString message;   ///< 给用户看的一句（Refused / Failed）
    QString category;  ///< 失败分类（回退本地引擎时用来冒泡说明「为什么音色变了」）
    bool cached = false;
    int ms = 0;
};

/// DSH 语音合成客户端（M3a）：`POST /pet/v1/tts` → `GET /pet/v1/tts/{key}.mp3`。
///
/// 口径对齐旧 Python `pet/tts/dsh.py`（插件 `api.ts`）：
/// - 请求体 `{text, entry?, session_id?}`，请求头 `x-pet-strips-actions: 1`（声明桌宠已在
///   客户端剥过括号动作）、`authorization: Bearer`；
/// - 响应 `{ok, url, key, ring, ringName, cached, ms}`；`key` 匹配 `^[0-9a-f]{8,64}$`
///   时本地缓存为 `<cacheDir>/dsh-<key>.mp3`（同键已有完整文件直接复用，不再下载）；
/// - HTTP 错误按插件错误体 `{error:{code,message}}` 分类：
///   403 `tts-disabled` = 结论（停链）；422 `tts-nothing-to-speak` = 没有可念的话；
///   其余 = 本次没出声（可回退本地引擎）；
/// - 音频准入：过短（<256 字节）或不是 MP3/WAV 魔数一律显式失败，不让静音混过。
class DshTts : public QObject {
    Q_OBJECT

public:
    explicit DshTts(QObject *parent = nullptr);
    ~DshTts() override;

    void setConnection(const DshConnection &conn);
    DshConnection connection() const { return m_conn; }
    bool enabled() const { return m_conn.enabled && !m_conn.baseUrl.isEmpty(); }
    bool isBusy() const { return m_phase != Phase::Idle; }

    /// 开始合成一句。正忙 / 未启用 / 空文本返回 false（不产生信号）。
    /// 结果（成功 / 无可念 / 拒绝 / 失败）一律经 finished 信号回传（异步一次）。
    bool synthesize(const QString &text, const TtsScope &scope, const QString &cacheDir);

    /// 取消在飞的请求（不发 finished、不算故障）。
    void cancel();

    /// 失败原因归类（给用户看的一句，不带地址 / 口令细节）。
    static QString fallbackCategory(const QString &message);

    /// 音频字节准入：≥256 字节且头部是 MP3（ID3 / 帧同步）或 RIFF/WAVE。
    static bool looksPlayableAudio(const QByteArray &bytes);

signals:
    void finished(const pet::TtsOutcome &outcome);

private:
    enum class Phase { Idle, Posting, Fetching };

    void onPostFinished();
    void onAudioFinished();
    void finishOutcome(const TtsOutcome &outcome);
    void failOutcome(const QString &message, const QByteArray &rawBody = QByteArray(), int status = 0);

    DshConnection m_conn;
    QNetworkAccessManager *m_nam = nullptr;
    QPointer<QNetworkReply> m_reply;
    Phase m_phase = Phase::Idle;
    QString m_text;
    QString m_entry;
    QString m_sessionId;
    QString m_cacheDir;
    QString m_baseUrl;
    QString m_key;
    QString m_ring;
    QString m_ringName;
    QString m_audioUrl;
    bool m_cached = false;
    int m_ms = 0;
};

}  // namespace pet

Q_DECLARE_METATYPE(pet::TtsOutcome)
