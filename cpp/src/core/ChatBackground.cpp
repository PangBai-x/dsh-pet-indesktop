#include "core/ChatBackground.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

namespace pet::chatbg {

const QList<Theme> &themes() {
    // 与旧版 pet/chat/themes.py THEMES 一一对应。
    static const QList<Theme> list = {
        {QStringLiteral("whale"), QStringLiteral("蓝色幻想 · 鲸鱼娘"),
         QStringLiteral("whale.jpg"), QStringLiteral("#4a5fa8"),
         QRectF(0.56, 0.04, 0.38, 0.94), QStringLiteral("right"), false,
         QColor(253, 246, 236, 128)},
        {QStringLiteral("whale-v2"), QStringLiteral("星海鲸裙"),
         QStringLiteral("whale-v2.jpg"), QStringLiteral("#5a7fc8"),
         QRectF(0.04, 0.05, 0.42, 0.9), QStringLiteral("left"), false,
         QColor(240, 244, 252, 118)},
        {QStringLiteral("whale-mom"), QStringLiteral("鲸鱼妈妈"),
         QStringLiteral("whale-mom.jpg"), QStringLiteral("#d9a53c"),
         QRectF(0.25, 0.05, 0.5, 0.95), QStringLiteral("center"), false,
         QColor(247, 244, 252, 128)},
        {QStringLiteral("whale-song"), QStringLiteral("鲸吟"),
         QStringLiteral("whale-song.jpg"), QStringLiteral("#4d8fd4"),
         QRectF(0.02, 0.05, 0.45, 0.9), QStringLiteral("left"), false,
         QColor(244, 248, 253, 118)},
        {QStringLiteral("furina"), QStringLiteral("芙宁娜"),
         QStringLiteral("furina.jpg"), QStringLiteral("#4a5fb5"),
         QRectF(0.55, 0.1, 0.42, 0.85), QStringLiteral("right"), false,
         QColor(240, 246, 252, 128)},
        {QStringLiteral("harbor"), QStringLiteral("夕港"),
         QStringLiteral("harbor.jpg"), QStringLiteral("#ff9d5c"),
         QRectF(0.45, 0.05, 0.55, 0.95), QStringLiteral("right"), false,
         QColor(253, 244, 236, 138)},
        {QStringLiteral("cyber-night"), QStringLiteral("赛博夜城"),
         QStringLiteral("cyber-night.jpg"), QStringLiteral("#00e5ff"),
         QRectF(0.25, 0.15, 0.5, 0.7), QStringLiteral("center"), true,
         QColor(10, 14, 28, 110)},
        {QStringLiteral("miku"), QStringLiteral("电子歌姬"),
         QStringLiteral("miku.jpg"), QStringLiteral("#2e9bff"),
         QRectF(0.25, 0.05, 0.5, 0.9), QStringLiteral("center"), false,
         QColor(238, 250, 248, 128)},
        {QStringLiteral("summer"), QStringLiteral("夏沫琉璃"),
         QStringLiteral("summer.jpg"), QStringLiteral("#2fa5b8"),
         QRectF(0.2, 0.2, 0.6, 0.6), QStringLiteral("center"), false,
         QColor(244, 250, 250, 122)},
    };
    return list;
}

const Theme *findTheme(const QString &key) {
    for (const Theme &theme : themes()) {
        if (theme.key == key)
            return &theme;
    }
    return nullptr;
}

QRectF defaultFocus() {
    return QRectF(0.25, 0.0, 0.5, 1.0);
}

QString normalizeFill(const QString &fill) {
    const QString text = fill.trimmed();
    if (text == QLatin1String("cover") || text == QLatin1String("contain")
        || text == QLatin1String("stretch"))
        return text;
    return QStringLiteral("cover");
}

int clampOpacity(int opacity) {
    return qBound(10, opacity, 100);
}

int clampCardOpacity(int opacity) {
    return qBound(10, opacity, 100);
}

bool normalizeCrop(const QJsonValue &value, QRectF *out) {
    if (!value.isArray())
        return false;
    const QJsonArray arr = value.toArray();
    if (arr.size() != 4)
        return false;
    double nums[4] = {0.0, 0.0, 0.0, 0.0};
    for (int i = 0; i < 4; ++i) {
        const QJsonValue v = arr.at(i);
        if (!v.isDouble())
            return false;
        const double d = v.toDouble();
        if (!qIsFinite(d))
            return false;
        nums[i] = d;
    }
    qreal w = nums[2];
    qreal h = nums[3];
    if (w <= 0.0 || h <= 0.0)
        return false;
    w = qMin(w, 1.0);
    h = qMin(h, 1.0);
    const qreal x = qBound(0.0, qreal(nums[0]), 1.0 - w);
    const qreal y = qBound(0.0, qreal(nums[1]), 1.0 - h);
    if (out != nullptr)
        *out = QRectF(x, y, w, h);
    return true;
}

QMap<QString, QRectF> cleanCrops(const QJsonObject &obj) {
    QMap<QString, QRectF> result;
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        const QString key = it.key().trimmed();
        if (key.isEmpty())
            continue;
        QRectF box;
        if (normalizeCrop(it.value(), &box))
            result.insert(key, box);
    }
    return result;
}

QJsonObject cropsToJson(const QMap<QString, QRectF> &crops) {
    QJsonObject obj;
    for (auto it = crops.constBegin(); it != crops.constEnd(); ++it) {
        QJsonArray arr;
        arr.append(qRound(it.value().x() * 10000.0) / 10000.0);
        arr.append(qRound(it.value().y() * 10000.0) / 10000.0);
        arr.append(qRound(it.value().width() * 10000.0) / 10000.0);
        arr.append(qRound(it.value().height() * 10000.0) / 10000.0);
        obj.insert(it.key(), arr);
    }
    return obj;
}

QString resolveImagePath(const QString &value, const QString &assetsDir) {
    const QString text = value.trimmed();
    if (text.isEmpty())
        return QString();
    if (text.startsWith(QLatin1String("builtin:"))) {
        const Theme *theme = findTheme(text.mid(8));
        if (theme == nullptr || assetsDir.trimmed().isEmpty())
            return QString();
        const QString path = QDir(QDir::cleanPath(assetsDir))
                                 .filePath(QStringLiteral("chat/") + theme->file);
        return QFileInfo(path).isFile() ? QDir::cleanPath(path) : QString();
    }
    QString path = text;
    if (path.startsWith(QLatin1String("~/")))
        path = QDir::homePath() + path.mid(1);
    if (!QFileInfo(path).isFile())
        return QString();
    return QDir::cleanPath(path);
}

QRectF focusRect(const QString &value, const QMap<QString, QRectF> &crops) {
    const QString key = value.trimmed();
    const auto it = crops.constFind(key);
    if (it != crops.constEnd())
        return it.value();
    if (key.startsWith(QLatin1String("builtin:"))) {
        if (const Theme *theme = findTheme(key.mid(8)))
            return theme->focus;
    }
    return defaultFocus();
}

QSizeF scaledSize(const QSizeF &art, const QSizeF &target, const QString &fill) {
    if (art.isEmpty() || target.isEmpty())
        return QSizeF();
    const QString mode = normalizeFill(fill);
    if (mode == QLatin1String("stretch"))
        return target;
    const qreal sx = target.width() / art.width();
    const qreal sy = target.height() / art.height();
    const qreal scale = mode == QLatin1String("contain") ? qMin(sx, sy) : qMax(sx, sy);
    return QSizeF(art.width() * scale, art.height() * scale);
}

QPointF drawOffset(const QRectF &target, const QSizeF &scaled, const QRectF &focus,
                   const QString &fill) {
    if (normalizeFill(fill) != QLatin1String("cover")) {
        return QPointF(target.left() + (target.width() - scaled.width()) / 2.0,
                       target.top() + (target.height() - scaled.height()) / 2.0);
    }
    const qreal fx = focus.x();
    const qreal fy = focus.y();
    const qreal fw = focus.width();
    const qreal fh = focus.height();
    const qreal sw = scaled.width();
    const qreal sh = scaled.height();
    const qreal left = target.left();
    const qreal top = target.top();
    const qreal tw = target.width();
    const qreal th = target.height();
    qreal x = left + tw / 2.0 - (fx + fw / 2.0) * sw;
    qreal y = top + th / 2.0 - (fy + fh / 2.0) * sh;
    if (fw * sw <= tw) {
        const qreal lo = left + tw - (fx + fw) * sw;
        const qreal hi = left - fx * sw;
        x = qMin(qMax(x, lo), hi);
    }
    if (fh * sh <= th) {
        const qreal lo = top + th - (fy + fh) * sh;
        const qreal hi = top - fy * sh;
        y = qMin(qMax(y, lo), hi);
    }
    x = qMin(qMax(x, left + tw - sw), left);
    y = qMin(qMax(y, top + th - sh), top);
    return QPointF(x, y);
}

QRectF clampCropBox(qreal x, qreal y, qreal w, qreal artRatio, qreal viewAspect) {
    const qreal aspect = viewAspect > 0.0 ? viewAspect : kDefaultViewAspect;
    const qreal ratio = artRatio > 0.0 ? artRatio : 1.0;
    w = qBound(kMinCropWidth, w, 1.0);
    qreal h = w * ratio / aspect;
    if (h > 1.0) {
        h = 1.0;
        w = qBound(kMinCropWidth, h * aspect / ratio, 1.0);
    }
    x = qBound(0.0, x, 1.0 - w);
    y = qBound(0.0, y, 1.0 - h);
    return QRectF(x, y, w, h);
}

QRectF defaultCropBox(qreal artRatio, qreal viewAspect) {
    const qreal aspect = viewAspect > 0.0 ? viewAspect : kDefaultViewAspect;
    const qreal ratio = artRatio > 0.0 ? artRatio : 1.0;
    const qreal w = qMin(0.9, aspect / ratio);
    const QRectF provisional = clampCropBox((1.0 - w) / 2.0, 0.0, w, ratio, aspect);
    return QRectF((1.0 - provisional.width()) / 2.0,
                  (1.0 - provisional.height()) / 2.0,
                  provisional.width(), provisional.height());
}

qreal viewAspectFor(const QString &uiStyle) {
    // 取景按背景值共用（两种窗口同一张背景共用 chat_bg_crops），纵横比只决定编辑器里
    // 选区的形状 = 当前要调的那种窗口的形状。
    return uiStyle == QLatin1String("classic") ? 430.0 / 780.0 : kDefaultViewAspect;
}

Background resolveBackground(const QString &value, int opacity, const QString &fill,
                             const QMap<QString, QRectF> &crops, const QString &assetsDir) {
    Background bg;
    bg.value = value.trimmed();
    bg.opacity = clampOpacity(opacity);
    bg.fill = normalizeFill(fill);
    bg.imagePath = resolveImagePath(bg.value, assetsDir);
    bg.focus = focusRect(bg.value, crops);
    if (bg.value.startsWith(QLatin1String("builtin:"))) {
        if (const Theme *theme = findTheme(bg.value.mid(8))) {
            bg.themeSelected = true;
            bg.dark = theme->dark;
            bg.scrim = theme->scrim;
            bg.accent = theme->accent;
        }
    }
    return bg;
}

namespace {
QPixmap scaledPixmap(const QPixmap &source, const QSize &need, const QString &fill) {
    const QString mode = normalizeFill(fill);
    Qt::AspectRatioMode ratio = Qt::KeepAspectRatioByExpanding;
    if (mode == QLatin1String("contain"))
        ratio = Qt::KeepAspectRatio;
    else if (mode == QLatin1String("stretch"))
        ratio = Qt::IgnoreAspectRatio;
    return source.scaled(need, ratio, Qt::SmoothTransformation);
}
}  // namespace

bool paintBackground(QPainter &painter, const QRectF &target, const QPixmap &source,
                     const Background &background, PaintCache &cache,
                     qreal cornerRadius) {
    if (source.isNull() || target.isEmpty())
        return false;
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    if (cornerRadius > 0.0) {
        QPainterPath clip;
        clip.addRoundedRect(target, cornerRadius, cornerRadius);
        painter.setClipPath(clip);
        painter.fillPath(clip, QColor(QStringLiteral("#ffffff")));
    } else {
        painter.fillRect(target, QColor(QStringLiteral("#ffffff")));
    }
    const QSize need(qMax(1, qRound(target.width())), qMax(1, qRound(target.height())));
    if (cache.scaled.isNull() || cache.scaledFor != need || cache.fill != background.fill) {
        cache.scaled = scaledPixmap(source, need, background.fill);
        cache.scaledFor = need;
        cache.fill = background.fill;
    }
    if (!cache.scaled.isNull()) {
        const QPointF offset =
            drawOffset(target, QSizeF(cache.scaled.size()), background.focus, background.fill);
        painter.setOpacity(clampOpacity(background.opacity) / 100.0);
        painter.drawPixmap(offset, cache.scaled);
        painter.setOpacity(1.0);
    }
    if (background.themeSelected)
        painter.fillRect(target, background.scrim);
    painter.restore();
    return true;
}

}  // namespace pet::chatbg
