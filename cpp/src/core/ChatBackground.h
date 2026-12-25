#pragma once

#include <QColor>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QMap>
#include <QPixmap>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>

class QPainter;

namespace pet::chatbg {

/// 对话窗内置背景主题（M4-T32，移植自旧版 `pet/chat/themes.py` 的 THEMES 九套：
/// 壁纸 `assets/chat/<file>` + 强调色 + 主体取景框 + 明/暗面板 + 纱罩）。
struct Theme {
    QString key;       // whale / whale-v2 / …（配置值 builtin:<key>）
    QString name;      // 设置下拉展示名
    QString file;      // assets/chat/<file>
    QString accent;    // 主题强调色
    QRectF focus;      // 归一化主体框 (x, y, w, h)
    QString anchor;    // 画面主体所在侧 left / center / right
    bool dark = false; // 深色面板 + 亮字
    QColor scrim;      // 主题纱罩（含 alpha）
};

/// 九套内置主题，顺序即设置下拉顺序。
const QList<Theme> &themes();
const Theme *findTheme(const QString &key);

/// 无主题 / 无自定义取景时的兜底取景框（画面中央竖条，同旧版 DEFAULT_FOCUS）。
QRectF defaultFocus();

QString normalizeFill(const QString &fill);  ///< cover / contain / stretch；其余回 cover
int clampOpacity(int opacity);               ///< 10..100
int clampCardOpacity(int opacity);           ///< 10..100

/// 归一化裁切选区：4 个有限数、w/h > 0，夹进画布 [0,1] 内。不合法返回 false。
bool normalizeCrop(const QJsonValue &value, QRectF *out);
QMap<QString, QRectF> cleanCrops(const QJsonObject &obj);
QJsonObject cropsToJson(const QMap<QString, QRectF> &crops);

/// 背景值 → 图片路径：`builtin:<key>` → `<assetsDir>/chat/<file>`；否则按自定义
/// 路径（支持 `~` 展开，同旧版 Path.expanduser）。不存在/空值返回空字符串。
QString resolveImagePath(const QString &value, const QString &assetsDir);

/// 某张背景当前生效的取景框：`chat_bg_crops[value]` 自定义选区优先，其次主题
/// 默认 focus，无主题回兜底 defaultFocus（同旧版 background_focus_rect）。
QRectF focusRect(const QString &value, const QMap<QString, QRectF> &crops);

/// 按 fill 语义缩放后的逻辑尺寸（同旧版 scale_background_pixmap）：
/// cover = 等比铺满（可能超出目标、由偏移裁掉）；contain = 完整显示；stretch = 拉伸。
QSizeF scaledSize(const QSizeF &art, const QSizeF &target, const QString &fill);

/// 背景图左上角绘制偏移（同旧版 background_draw_offset）：cover 平移使焦点框
/// 完整可见并始终钳制在覆盖边界内（不留白边）；contain/stretch 居中。
QPointF drawOffset(const QRectF &target, const QSizeF &scaled, const QRectF &focus,
                   const QString &fill);

/// 裁切选区最小宽度（归一化，同旧版 crop_dialog.MIN_COVER）。
constexpr qreal kMinCropWidth = 0.12;
/// 裁切选区纵横比缺省值：C++ 对话窗默认尺寸 700×700（见 ChatWindow 构造）。
constexpr qreal kDefaultViewAspect = 1.0;

/// 裁切编辑器里选区的纵横比按对话窗口风格取（M4-T88，旧版 themes.CHAT_UI_VIEW_ASPECT）：
/// classic = 经典手机窗默认 430×780；其余（modern / 脏值）= kDefaultViewAspect。
qreal viewAspectFor(const QString &uiStyle);

/// 把选区夹回画面内并按 viewAspect 保纵横比（裁切编辑器拖拽/缩放共用）。
QRectF clampCropBox(qreal x, qreal y, qreal w, qreal artRatio, qreal viewAspect);
/// 默认裁切选区：按 viewAspect 居中，宽度上限 0.9。
QRectF defaultCropBox(qreal artRatio, qreal viewAspect);

/// 解析后的背景渲染规格（ChatWindow 与 QuickChatBubble 共用）。
struct Background {
    QString value;      ///< 配置原值（"" / builtin:key / 自定义路径）
    QString imagePath;  ///< 可用图片路径；空 = 纯色背景
    int opacity = 100;  ///< 图片不透明度 10..100
    QString fill = QStringLiteral("cover");
    QRectF focus;       ///< 生效取景框（归一化）
    bool themeSelected = false;  ///< 值是内置主题（纱罩 / 明暗面板生效）
    bool dark = false;
    QColor scrim;
    QString accent;
    bool hasImage() const { return !imagePath.isEmpty(); }
};

/// 从配置值解析背景（裁剪选区 / 主题 / 图片路径统一入口）。
Background resolveBackground(const QString &value, int opacity, const QString &fill,
                             const QMap<QString, QRectF> &crops, const QString &assetsDir);

/// 背景绘制缓存（目标尺寸或填充方式变化时重建缩放图）。
struct PaintCache {
    QPixmap scaled;
    QSize scaledFor;
    QString fill;
};

/// 把背景画进 target：白底 + 缩放图（按 opacity）+ 主题纱罩；cornerRadius > 0 时
/// 按圆角裁切。source 为空/无效时返回 false（调用方走纯色底）。
bool paintBackground(QPainter &painter, const QRectF &target, const QPixmap &source,
                     const Background &background, PaintCache &cache,
                     qreal cornerRadius = 0.0);

}  // namespace pet::chatbg
