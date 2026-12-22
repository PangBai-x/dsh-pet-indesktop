#pragma once

#include <QJsonObject>
#include <QPoint>
#include <QString>
#include <QStringList>

namespace pet {

/// C++ 版的精简配置（M0 只含主宠窗口能用到的最小字段）。
///
/// 与旧 Python 版刻意分文件/分目录：并存期两边互不踩配置。后续里程碑逐步补齐
/// 角色/边界/热键/语音/DSH 等配置项（字段名与旧版 `config.json` 保持兼容，
/// 便于最后切换时一键导入）。
struct Config {
    QString character = QStringLiteral("dafeiyu");
    /// 窗口左上角（屏幕坐标）；(-1, -1) 表示未记录，按默认右下角。
    QPoint windowPos{-1, -1};
    /// 鼠标点击穿透（M0 先只持久化，M1 接 Win32 透传）。
    bool clickThrough = false;
    /// 点击音效开关与音量（0-100）。
    bool clickSoundEnabled = true;
    int clickSoundVolume = 70;
    /// 点击回应时是否弹自言自语气泡（旧版键 click_show_self_talk，默认关）。
    bool clickShowSelfTalk = false;
    /// 闲置自动自言自语开关（M1 只持久化，自动节奏在后续接入）。
    bool selfTalkEnabled = false;
    /// 自言自语候选台词（旧版键 self_talk_texts，默认五句）。
    QStringList selfTalkTexts;
    /// 气泡自动隐藏时长（秒，旧版键 self_talk_duration_seconds，默认 3.2）。
    double selfTalkDurationSeconds = 3.2;

    static QStringList defaultSelfTalkTexts();
    static Config defaults();
    QJsonObject toJson() const;
    /// 容错解析：字段缺失/类型不对一律取默认值（不因为一条脏字段崩掉整份配置）。
    static Config fromJson(const QJsonObject &obj);
};

/// 配置读写（`<dataDir>/cpp-config.json`，原子替换写盘）。
class ConfigStore {
public:
    explicit ConfigStore(QString dataDir);

    /// 读取配置。文件不存在视为首次启动（返回 true，使用默认值）；文件损坏/解析失败
    /// 时保留默认值并返回 false（由调用方记日志，不抛异常）。
    bool load();

    /// 原子写盘（QSaveFile）。失败返回 false，原因见 lastError()。
    bool save() const;

    Config &config() { return m_config; }
    const Config &config() const { return m_config; }
    QString filePath() const { return m_filePath; }
    QString lastError() const { return m_lastError; }

private:
    QString m_dataDir;
    QString m_filePath;
    Config m_config;
    mutable QString m_lastError;
};

}  // namespace pet
