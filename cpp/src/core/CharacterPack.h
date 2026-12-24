#pragma once

#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QPair>
#include <QString>
#include <QStringList>

namespace pet::charpack {

/// 角色包契约常量（移植旧版 `pet/character_pack.py` 与 `pet/frameseq_provision.py`）。
inline constexpr int kSchema = 1;
inline const QString kIndexName = QStringLiteral("character.json");
inline const QString kActiveName = QStringLiteral("active.json");
inline const QString kEncoderDesc =
    QStringLiteral("libwebp lossless (bgra straight, unblend-white-v6)");
/// core 分件必须覆盖的交互闭包（缺任何一类，桌宠日常交互就缺一角）。
inline const QStringList kCoreRequiredCategories =
    {QStringLiteral("idle"), QStringLiteral("move"), QStringLiteral("turn"),
     QStringLiteral("click"), QStringLiteral("drag")};

/// 一个 clip 的索引条目（`dir` 是相对角色包根的 POSIX 路径）。
struct ClipEntry {
    QString name;
    QString category;
    QString dir;
    int frames = 0;
    int keyEvery = 12;
    QString part = QStringLiteral("core");
    QString contentSha;   ///< 64 位十六进制
    qint64 bytes = 0;
};

/// `character.json` 解析结果（无源帧序列角色包索引）。
struct CharacterIndex {
    int schema = 0;
    QString id;
    QString name;
    int canvasW = 0;
    int canvasH = 0;
    double fps = 0.0;
    QString pipeline;
    QString format;
    QStringList parts;
    QList<ClipEntry> clips;

    QMap<QString, QStringList> categories() const;
    bool valid() const { return schema == kSchema && !id.isEmpty() && !clips.isEmpty(); }
};

/// 解析 `character.json` 对象；失败返回 false 并写 error（非法即拒，不静默）。
bool parseIndex(const QJsonObject &data, CharacterIndex *out, QString *error = nullptr);
/// 读 `<dir>/character.json`；文件不存在返回 false 且不填 error（老包/开发树）。
/// 解析失败返回 false 并填 error（「索引坏了」与「没有索引」严格区分）。
bool loadIndex(const QString &dir, CharacterIndex *out, QString *error = nullptr);

/// 采纳闸门：帧序列目录能否当 `entry` 播放（失败关闭，返回是否通过 + 原因）。
/// `meta` = clip 目录 meta.json；`frameNames` = 实际 f_*.webp 文件名列表。
QPair<bool, QString> admissible(const ClipEntry &entry, const QJsonObject &meta,
                                const QStringList &frameNames, const QString &encoder,
                                double fps, int canvasW, int canvasH);

/// core 闭包的可玩性缺口（空 = core 闭环可激活；非空 = 缺口描述列表）。
QStringList coreGaps(const QString &root, const CharacterIndex &index);

/// 把 `versionDir` 设为该角色的活动包（原子写 active.json；写前必须过 core 闭包）。
bool setActive(const QString &versionDir);
/// 读 `<base>/active.json` 指向的版本目录（指针非法/目标缺失/不闭环 → 空串，不抛）。
QString activeVersionDir(const QString &base);

/// 相对路径安全校验：不允许绝对路径、盘符、`..` 上跳（下载包必须防穿越）。
bool safeRelDir(const QString &value, QString *normalized = nullptr);

}  // namespace pet::charpack
