#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>

namespace pet {

/// 助手回复朗读器（M3a）：把一条 AI 回复按 `speech::splitSentences` 拆句，
/// 通道空闲时逐句送进语音通道（单句上限 80 字，边念边等合成）。
///
/// 与旧 Python `ChatReplyReader` 同口径：
/// - 新回复替换同源（主人路径）尚未播出的排队句；正在播的句子不打断；
/// - 通道忙（合成中 / 正在出声）时每 250ms 再试一次（不空转）；
/// - `enabled` 每次现读配置（热开关）；关掉后清空队列；
/// - 每句带归属（会话 id / 入口名）随句交给 speak，插件据此按所属档的 TTS 链与音色念。
class ReplySpeechReader : public QObject {
    Q_OBJECT

public:
    using SpeakFn = std::function<bool(const QString &sentence, const QString &sessionId,
                                       const QString &entry)>;
    using IdleFn = std::function<bool()>;
    using EnabledFn = std::function<bool()>;

    explicit ReplySpeechReader(QObject *parent = nullptr);

    void setSpeak(SpeakFn fn) { m_speak = std::move(fn); }
    void setIdle(IdleFn fn) { m_channelIdle = std::move(fn); }
    void setEnabled(EnabledFn fn) { m_enabled = std::move(fn); }

    /// 收到一条完整回复：拆句 → 替换**同源**未播句 → 按优先级入队 → 开始/继续念。
    /// source 空 = 主人聊天路径（默认优先级 0）；live/主动搭话带各自 source 与 priority
    /// （礼物 0 > 主人弹幕 1 > 弹幕 2；同源连发只替换该源，不作废更高优先级）。
    void feed(const QString &text, const QString &sessionId = QString(),
              const QString &entry = QString(), const QString &source = QString(),
              int priority = -1);
    /// 手动朗读（对话窗「朗读」按钮）：无视自动朗读开关，强制念完这一条。
    /// 返回是否排入了至少一句（空/拆不出句子返回 false；4.4.195 点击语音门禁用）。
    bool speakNow(const QString &text, const QString &sessionId = QString(),
                  const QString &entry = QString());
    /// 通道空闲就送下一句；忙则排一次重试。
    void pump();
    /// 退订语义：清队列并让还在飞的延迟回调作废（不打断正在播的那句）。
    void stop();

    int pending() const { return m_queue.size(); }
    bool enabled() const;

signals:
    void fed(int sentenceCount);

private:
    struct QueuedSentence {
        QString text;
        QString sessionId;
        QString entry;
        QString source;
        int priority = 0;
    };

    void schedulePump();

    SpeakFn m_speak;
    IdleFn m_channelIdle;
    EnabledFn m_enabled;
    QList<QueuedSentence> m_queue;
    QTimer m_timer;
    bool m_pumpScheduled = false;
    bool m_manual = false;
};

}  // namespace pet
