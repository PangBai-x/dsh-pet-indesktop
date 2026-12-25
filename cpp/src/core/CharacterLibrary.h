#pragma once

#include <QHash>
#include <QList>
#include <QRect>
#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>

namespace pet {

/// 一个动画片段（中文名 + 绝对路径）。
struct CharacterClip {
    QString name;
    QString path;
};

/// 移动动画的步态数据（`videos/move_strides.json` 每素材一项）。
struct MoveMotion {
    double stridePx = 120.0;   // scale=1.0 时每圈地面位移（px）
    QVector<double> curve;     // 圈内逐帧累计位移进度 0..1（可空＝线性）
};

/// 角色动画素材索引：扫描 ``assets/characters/<id>/videos`` 下的分类目录。
///
/// 目录约定（与 Python 版 catalog 一致）：
///   idle/   待机循环（取第一个 webm，默认 待机呼吸休闲.webm）
///   click/  点击回应（随机挑一条一次性播放）
///   drag/   被鼠标拖拽悬空反馈（拖动期间循环）
///   turn/   转向（东张西望）
///   move/   位移动作（螃蟹走路 / 漂浮踏步 / 左转奔跑）
///   random/ 动作池（42 条随机动作）
///   其余目录（含角色包自带的 events/<事件>/）：**都进随机动作池**（旧版 catalog
///            build_categories 口径，目录内容递归收集、同名只留第一条）
/// 另外两条旧版规则（M4-T82）：
///   - move/ 里文件名含「原地」的素材只播姿态、不带着窗口跑，降级进动作池；
///   - `idle_turn/` 兼容旧结构（待机 + 转向合并目录），按关键词拆回待机 / 转向。
/// 画布固定 640×360，脚底在 y=330（动画绘制口径）。
class CharacterLibrary {
public:
    static constexpr int kCanvasWidth = 640;
    static constexpr int kCanvasHeight = 360;
    static constexpr int kFeetY = 330;
    static constexpr double kDefaultScale = 0.72;

    /// ``shenshen``（旧角色 id）归一为 ``dafeiyu``；其余原样返回。
    static QString canonicalId(const QString &id);

    /// 扫描素材。失败返回 false 并把原因写 error；目录缺失不崩（各列表为空）。
    /// ``userDataDir`` 非空时优先用 `<userDataDir>/characters/<id>`（用户导入的
    /// 角色包，M4-T10-7），目录不存在回退内置 `<assetsDir>/characters/<id>`。
    bool load(const QString &assetsDir, const QString &characterId,
              QString *error = nullptr, const QString &userDataDir = QString());

    bool isValid() const { return !m_videosDir.isEmpty(); }
    QString videosDir() const { return m_videosDir; }
    QString characterId() const { return m_characterId; }
    QString displayName() const { return m_displayName; }
    /// manifest `theme_color`（M4-T11 角色主题色；缺省空串——UiTheme 按 id 映射）。
    QString themeColor() const { return m_themeColor; }
    QRect bodyBox() const { return m_bodyBox; }
    QRect headBox() const { return m_headBox; }

    const CharacterClip &idleClip() const { return m_idle; }
    const QList<CharacterClip> &clickClips() const { return m_clicks; }
    const CharacterClip &dragClip() const { return m_drag; }
    const QList<CharacterClip> &turnClips() const { return m_turns; }
    const QList<CharacterClip> &moveClips() const { return m_moves; }
    const QList<CharacterClip> &randomClips() const { return m_random; }
    /// 内含可读文字的动画（`videos/text_clips.json` 的 `no_mirror`，按片段名）：
    /// 朝右时不做水平镜像，否则文字反着显示。缺文件 / 解析失败 = 空集。
    const QSet<QString> &noMirror() const { return m_noMirror; }

    /// 移动动画步幅（scale=1.0，px）；缺 `move_strides.json` 项时回落 120。
    double moveStride(const QString &clipName) const;
    /// 移动动画圈内逐帧位移曲线；无数据返回空（调用方按线性进度）。
    QVector<double> moveCurve(const QString &clipName) const;

    int totalClipCount() const;

private:
    /// 无源帧序列包（`character.json` + 采纳闸门）加载；成功填好各 clip 列表。
    bool loadFromPack(const QString &packDir, QString *error);
    /// 从包根读 manifest.json / move_strides.json / text_clips.json（可选 sidecar）。
    void loadPackSidecars(const QString &packDir);
    /// 随机动作池去重追加（同名只留第一条——旧版 acts 按名去重）。
    void appendRandom(const CharacterClip &clip);
    /// 「原地」移动素材降级：只播姿态不位移，挪进动作池。
    void demoteInPlaceMoves();

    QString m_characterId;
    QString m_videosDir;
    QString m_displayName;
    QString m_themeColor;
    QRect m_bodyBox;
    QRect m_headBox;
    CharacterClip m_idle;
    QList<CharacterClip> m_clicks;
    CharacterClip m_drag;
    QList<CharacterClip> m_turns;
    QList<CharacterClip> m_moves;
    QList<CharacterClip> m_random;
    QSet<QString> m_noMirror;
    QHash<QString, MoveMotion> m_moveMotions;
};

}  // namespace pet
