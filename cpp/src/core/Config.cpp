#include "core/Config.h"

#include "core/DshProtocol.h"
#include "core/HotkeySpec.h"

#include <QDir>
#include <QtGlobal>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QSaveFile>

namespace pet {

QStringList Config::defaultSelfTalkTexts() {
    return {QStringLiteral("好女孩……"), QStringLiteral("好模型……"),
            QStringLiteral("欧鲸鲸……"), QStringLiteral("今天也要认真工作呀。"),
            QStringLiteral("再陪你一会儿。")};
}

Config Config::defaults() {
    Config cfg;
    cfg.selfTalkTexts = defaultSelfTalkTexts();
    return cfg;
}

QJsonObject Config::toJson() const {
    QJsonObject root;
    root.insert(QStringLiteral("character"), character);
    QJsonObject window;
    window.insert(QStringLiteral("x"), windowPos.x());
    window.insert(QStringLiteral("y"), windowPos.y());
    root.insert(QStringLiteral("window"), window);
    root.insert(QStringLiteral("click_through"), clickThrough);
    root.insert(QStringLiteral("click_sound_enabled"), clickSoundEnabled);
    root.insert(QStringLiteral("click_sound_volume"), clickSoundVolume);
    root.insert(QStringLiteral("click_show_self_talk"), clickShowSelfTalk);
    root.insert(QStringLiteral("self_talk_enabled"), selfTalkEnabled);
    QJsonArray texts;
    for (const QString &line : selfTalkTexts)
        texts.append(line);
    root.insert(QStringLiteral("self_talk_texts"), texts);
    root.insert(QStringLiteral("self_talk_duration_seconds"), selfTalkDurationSeconds);
    root.insert(QStringLiteral("self_talk_min_interval"), selfTalkMinInterval);
    root.insert(QStringLiteral("self_talk_max_interval"), selfTalkMaxInterval);
    root.insert(QStringLiteral("facing"), facing);
    root.insert(QStringLiteral("no_move"), noMove);
    root.insert(QStringLiteral("drag_physics"), dragPhysics);
    root.insert(QStringLiteral("throw_strength"), throwStrength);
    // 聊天与 DSH 连接面：嵌套形状与旧 Python `config.json` 的 chat.dsh 一致，
    // 便于最后切换时直接导入（无本地 provider 字段）。
    QJsonObject dsh;
    dsh.insert(QStringLiteral("enabled"), dshEnabled);
    dsh.insert(QStringLiteral("base_url"), dshBaseUrl);
    dsh.insert(QStringLiteral("token"), dshToken);
    dsh.insert(QStringLiteral("entry"), dshEntry);
    QJsonObject chat;
    chat.insert(QStringLiteral("enabled"), chatEnabled);
    chat.insert(QStringLiteral("dsh"), dsh);
    root.insert(QStringLiteral("chat"), chat);
    root.insert(QStringLiteral("file_interpret"),
                QJsonObject{{QStringLiteral("enabled"), fileInterpretEnabled}});
    root.insert(QStringLiteral("chat_reply_voice_enabled"), chatReplyVoiceEnabled);
    root.insert(QStringLiteral("chat_reply_voice_volume"), chatReplyVoiceVolume);
    root.insert(QStringLiteral("voice_chime_voice"), edgeTtsVoice);
    root.insert(QStringLiteral("voice_chime_rate"), edgeTtsRate);
    root.insert(QStringLiteral("voice_chime_pitch"), edgeTtsPitch);
    root.insert(QStringLiteral("hotkey_look_screen"), hotkeyLookScreen);
    root.insert(QStringLiteral("hotkey_screen_capture"), hotkeyScreenCapture);
    root.insert(QStringLiteral("hotkey_voice_record"), hotkeyVoiceRecord);
    root.insert(QStringLiteral("hotkey_voice_send"), hotkeyVoiceSend);
    root.insert(QStringLiteral("hotkey_voice_capture"), hotkeyVoiceCapture);
    return root;
}

static int intOr(const QJsonValue &value, int fallback) {
    if (value.isDouble()) {
        const double d = value.toDouble();
        if (d >= -1000000.0 && d <= 1000000.0)
            return static_cast<int>(d);
    }
    return fallback;
}

Config Config::fromJson(const QJsonObject &obj) {
    Config cfg = Config::defaults();

    const QJsonValue character = obj.value(QStringLiteral("character"));
    if (character.isString() && !character.toString().trimmed().isEmpty())
        cfg.character = character.toString().trimmed();

    const QJsonValue windowValue = obj.value(QStringLiteral("window"));
    if (windowValue.isObject()) {
        const QJsonObject window = windowValue.toObject();
        cfg.windowPos = QPoint(
            intOr(window.value(QStringLiteral("x")), -1),
            intOr(window.value(QStringLiteral("y")), -1));
    }

    if (obj.value(QStringLiteral("click_through")).isBool())
        cfg.clickThrough = obj.value(QStringLiteral("click_through")).toBool();
    if (obj.value(QStringLiteral("click_sound_enabled")).isBool())
        cfg.clickSoundEnabled = obj.value(QStringLiteral("click_sound_enabled")).toBool();
    cfg.clickSoundVolume = qBound(0, intOr(obj.value(QStringLiteral("click_sound_volume")), 70), 100);
    if (obj.value(QStringLiteral("click_show_self_talk")).isBool())
        cfg.clickShowSelfTalk = obj.value(QStringLiteral("click_show_self_talk")).toBool();
    if (obj.value(QStringLiteral("self_talk_enabled")).isBool())
        cfg.selfTalkEnabled = obj.value(QStringLiteral("self_talk_enabled")).toBool();

    const QJsonValue textsValue = obj.value(QStringLiteral("self_talk_texts"));
    if (textsValue.isArray()) {
        QStringList texts;
        for (const QJsonValue &v : textsValue.toArray()) {
            if (v.isString()) {
                const QString line = v.toString().trimmed();
                if (!line.isEmpty())
                    texts.append(line);
            }
        }
        if (!texts.isEmpty())
            cfg.selfTalkTexts = texts;
    }
    if (obj.value(QStringLiteral("self_talk_duration_seconds")).isDouble()) {
        const double d = obj.value(QStringLiteral("self_talk_duration_seconds")).toDouble();
        if (d >= 1.0 && d <= 300.0)
            cfg.selfTalkDurationSeconds = d;
        else
            cfg.selfTalkDurationSeconds = qBound(1.0, d, 300.0);
    }

    // 自动自言自语节奏：各夹 5–3600 秒，max 不得小于 min（脏值取默认再比较）。
    auto intervalOr = [&obj](const QString &key, double fallback) {
        const QJsonValue v = obj.value(key);
        if (!v.isDouble())
            return fallback;
        const double d = v.toDouble();
        if (v.isDouble() && (qIsNaN(d) || qIsInf(d)))
            return fallback;
        return qBound(5.0, d, 3600.0);
    };
    cfg.selfTalkMinInterval = intervalOr(QStringLiteral("self_talk_min_interval"), 20.0);
    cfg.selfTalkMaxInterval = intervalOr(QStringLiteral("self_talk_max_interval"), 60.0);
    if (cfg.selfTalkMaxInterval < cfg.selfTalkMinInterval)
        cfg.selfTalkMaxInterval = cfg.selfTalkMinInterval;

    if (obj.value(QStringLiteral("no_move")).isBool())
        cfg.noMove = obj.value(QStringLiteral("no_move")).toBool();
    if (obj.value(QStringLiteral("drag_physics")).isBool())
        cfg.dragPhysics = obj.value(QStringLiteral("drag_physics")).toBool();

    const QJsonValue facing = obj.value(QStringLiteral("facing"));
    if (facing.isString() && facing.toString().trimmed().toLower() == QLatin1String("right"))
        cfg.facing = QStringLiteral("right");
    else
        cfg.facing = QStringLiteral("left");

    const QJsonValue strength = obj.value(QStringLiteral("throw_strength"));
    if (strength.isString()) {
        const QString s = strength.toString().trimmed().toLower();
        if (s == QLatin1String("gentle") || s == QLatin1String("standard") ||
            s == QLatin1String("strong") || s == QLatin1String("crazy"))
            cfg.throwStrength = s;
    }

    // 聊天与 DSH 连接面：缺字段取默认、类型不对忽略、地址/入口归一化（D78 旧端口迁移）。
    const QJsonValue chatValue = obj.value(QStringLiteral("chat"));
    if (chatValue.isObject()) {
        const QJsonObject chat = chatValue.toObject();
        if (chat.value(QStringLiteral("enabled")).isBool())
            cfg.chatEnabled = chat.value(QStringLiteral("enabled")).toBool();
        const QJsonValue dshValue = chat.value(QStringLiteral("dsh"));
        if (dshValue.isObject()) {
            const QJsonObject dsh = dshValue.toObject();
            if (dsh.value(QStringLiteral("enabled")).isBool())
                cfg.dshEnabled = dsh.value(QStringLiteral("enabled")).toBool();
            if (dsh.value(QStringLiteral("base_url")).isString())
                cfg.dshBaseUrl = dsh::normalizeBaseUrl(
                    dsh.value(QStringLiteral("base_url")).toString());
            if (dsh.value(QStringLiteral("token")).isString())
                cfg.dshToken = dsh.value(QStringLiteral("token")).toString().trimmed();
            if (dsh.value(QStringLiteral("entry")).isString())
                cfg.dshEntry = dsh::normalizeEntry(dsh.value(QStringLiteral("entry")).toString());
        }
    }
    const QJsonValue interpretValue = obj.value(QStringLiteral("file_interpret"));
    if (interpretValue.isObject()) {
        const QJsonValue enabled = interpretValue.toObject().value(QStringLiteral("enabled"));
        if (enabled.isBool())
            cfg.fileInterpretEnabled = enabled.toBool();
    }
    if (obj.value(QStringLiteral("chat_reply_voice_enabled")).isBool())
        cfg.chatReplyVoiceEnabled = obj.value(QStringLiteral("chat_reply_voice_enabled")).toBool();
    cfg.chatReplyVoiceVolume =
        qBound(0, intOr(obj.value(QStringLiteral("chat_reply_voice_volume")), 100), 100);
    {
        const QJsonValue voice = obj.value(QStringLiteral("voice_chime_voice"));
        if (voice.isString()) {
            const QString text = voice.toString().trimmed();
            if (!text.isEmpty())
                cfg.edgeTtsVoice = text.left(64);
        }
        cfg.edgeTtsRate = qBound(-100, intOr(obj.value(QStringLiteral("voice_chime_rate")), 0), 100);
        cfg.edgeTtsPitch = qBound(-50, intOr(obj.value(QStringLiteral("voice_chime_pitch")), 0), 50);
    }
    auto hotkeyOr = [&obj](const QString &key) {
        const QJsonValue v = obj.value(key);
        return v.isString() ? hotkey::normalize(v.toString()) : QString();
    };
    cfg.hotkeyLookScreen = hotkeyOr(QStringLiteral("hotkey_look_screen"));
    cfg.hotkeyScreenCapture = hotkeyOr(QStringLiteral("hotkey_screen_capture"));
    cfg.hotkeyVoiceRecord = hotkeyOr(QStringLiteral("hotkey_voice_record"));
    cfg.hotkeyVoiceSend = hotkeyOr(QStringLiteral("hotkey_voice_send"));
    cfg.hotkeyVoiceCapture = hotkeyOr(QStringLiteral("hotkey_voice_capture"));
    return cfg;
}

ConfigStore::ConfigStore(QString dataDir)
    : m_dataDir(std::move(dataDir)),
      m_filePath(QDir(m_dataDir).filePath(QStringLiteral("cpp-config.json"))) {}

bool ConfigStore::load() {
    m_config = Config::defaults();
    m_lastError.clear();

    QFile file(m_filePath);
    if (!file.exists())
        return true;  // 首次启动：默认值
    if (!file.open(QIODevice::ReadOnly)) {
        m_lastError = QStringLiteral("无法打开配置文件 %1：%2").arg(m_filePath, file.errorString());
        return false;
    }
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        m_lastError = QStringLiteral("配置文件不是合法 JSON 对象 %1：%2")
                          .arg(m_filePath, parseError.errorString());
        return false;
    }
    m_config = Config::fromJson(doc.object());
    return true;
}

bool ConfigStore::save() const {
    m_lastError.clear();
    if (!QDir().mkpath(m_dataDir)) {
        m_lastError = QStringLiteral("无法创建数据目录 %1").arg(m_dataDir);
        return false;
    }
    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        m_lastError = QStringLiteral("无法写入配置文件 %1：%2").arg(m_filePath, file.errorString());
        return false;
    }
    file.write(QJsonDocument(m_config.toJson()).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        m_lastError = QStringLiteral("保存配置文件失败 %1：%2").arg(m_filePath, file.errorString());
        return false;
    }
    return true;
}

}  // namespace pet
