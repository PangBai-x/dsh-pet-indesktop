#include "core/MenuIcons.h"

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPolygonF>
#include <QSet>

#include <cmath>

namespace pet::menuicons {

namespace {

constexpr double kPi = 3.14159265358979323846;

/// `~/` 开头按家目录展开（编辑器存的是绝对路径，这里只为手写配置兜底）。
QString expandUser(const QString &path)
{
    if (path.startsWith(QLatin1String("~/")))
        return QDir::homePath() + path.mid(1);
    return path;
}

void fillDot(QPainter &painter, const QPointF &center, double rx, double ry)
{
    painter.setBrush(QBrush(painter.pen().color()));
    painter.drawEllipse(center, rx, ry);
    painter.setBrush(Qt::NoBrush);
}

/// 16 单位网格上的语义图标，逐枚照旧版 `vector_menu_icon` 搬（细线、圆头、单色）。
void drawGlyph(QPainter &p, const QString &name)
{
    QPainterPath path;
    if (name == QLatin1String("chat")) {
        p.drawRoundedRect(QRectF(1.5, 2.0, 13.0, 9.5), 2.4, 2.4);
        path.moveTo(5.2, 11.2);
        path.lineTo(4.0, 14.0);
        path.lineTo(7.4, 11.5);
        p.drawPath(path);
        p.drawLine(QPointF(4.6, 6.7), QPointF(11.4, 6.7));
    } else if (name == QLatin1String("screen")) {
        p.drawRoundedRect(QRectF(1.5, 2.5, 13.0, 9.0), 1.6, 1.6);
        p.drawLine(QPointF(6.0, 13.5), QPointF(10.0, 13.5));
        p.drawLine(QPointF(8.0, 11.5), QPointF(8.0, 13.5));
        p.drawEllipse(QPointF(8.0, 7.0), 2.2, 1.5);
    } else if (name == QLatin1String("hide")) {
        p.drawEllipse(QPointF(8.0, 8.0), 6.0, 3.8);
        p.drawEllipse(QPointF(8.0, 8.0), 1.5, 1.5);
        p.drawLine(QPointF(2.5, 13.5), QPointF(13.5, 2.5));
    } else if (name == QLatin1String("update")) {
        p.drawArc(QRectF(2.0, 2.0, 12.0, 12.0), 35 * 16, 285 * 16);
        p.drawPolygon(QPolygonF{QPointF(10.7, 1.8), QPointF(14.0, 2.5), QPointF(12.0, 5.3)});
    } else if (name == QLatin1String("download")) {
        p.drawLine(QPointF(8.0, 2.0), QPointF(8.0, 10.0));
        p.drawLine(QPointF(4.8, 7.0), QPointF(8.0, 10.2));
        p.drawLine(QPointF(11.2, 7.0), QPointF(8.0, 10.2));
        p.drawLine(QPointF(3.0, 13.5), QPointF(13.0, 13.5));
    } else if (name == QLatin1String("settings")) {
        QPolygonF gear;
        for (int index = 0; index < 24; ++index) {
            const double angle = -kPi / 2 + index * kPi / 12;
            const double radius = index % 3 == 1 ? 6.2 : 5.15;
            gear.append(QPointF(8.0 + std::cos(angle) * radius,
                                8.0 + std::sin(angle) * radius));
        }
        p.drawPolygon(gear);
        p.drawEllipse(QPointF(8.0, 8.0), 2.15, 2.15);
    } else if (name == QLatin1String("weather")) {
        // 晴：太阳本体 + 八道短射线
        p.drawEllipse(QPointF(8.0, 8.0), 3.4, 3.4);
        for (int index = 0; index < 8; ++index) {
            const double angle = index * kPi / 4;
            p.drawLine(QPointF(8.0 + std::cos(angle) * 5.0, 8.0 + std::sin(angle) * 5.0),
                       QPointF(8.0 + std::cos(angle) * 7.0, 8.0 + std::sin(angle) * 7.0));
        }
    } else if (name == QLatin1String("play")) {
        p.drawPolygon(QPolygonF{QPointF(4.0, 2.5), QPointF(13.0, 8.0), QPointF(4.0, 13.5)});
    } else if (name == QLatin1String("pet")) {
        p.drawEllipse(QPointF(8.0, 9.4), 3.8, 3.2);
        static constexpr double kToes[][2] = {{3.8, 5.2}, {6.5, 3.6}, {9.5, 3.6}, {12.2, 5.2}};
        for (const auto &toe : kToes)
            p.drawEllipse(QPointF(toe[0], toe[1]), 1.25, 1.45);
    } else if (name == QLatin1String("interaction")) {
        p.drawEllipse(QPointF(7.0, 8.0), 3.0, 3.0);
        p.drawLine(QPointF(10.0, 10.2), QPointF(13.7, 13.5));
        p.drawLine(QPointF(2.0, 3.4), QPointF(3.5, 4.9));
        p.drawLine(QPointF(6.2, 1.5), QPointF(6.2, 3.5));
        p.drawLine(QPointF(1.5, 8.0), QPointF(3.5, 8.0));
    } else if (name == QLatin1String("speed")) {
        p.drawArc(QRectF(2.0, 3.0, 12.0, 12.0), 0, 180 * 16);
        p.drawLine(QPointF(8.0, 9.0), QPointF(11.6, 5.6));
        fillDot(p, QPointF(8.0, 9.0), 1.0, 1.0);
        p.drawLine(QPointF(3.0, 11.8), QPointF(13.0, 11.8));
    } else if (name == QLatin1String("physics")) {
        p.drawEllipse(QPointF(4.2, 4.0), 2.0, 2.0);
        path.moveTo(2.0, 12.8);
        path.cubicTo(5.0, 8.7, 8.8, 14.2, 14.0, 8.5);
        p.drawPath(path);
        p.drawLine(QPointF(11.0, 8.7), QPointF(14.0, 8.5));
        p.drawLine(QPointF(13.7, 8.5), QPointF(13.0, 11.4));
    } else if (name == QLatin1String("character")) {
        p.drawEllipse(QPointF(8.0, 5.0), 2.8, 2.8);
        p.drawArc(QRectF(2.8, 8.0, 10.4, 6.0), 18 * 16, 144 * 16);
    } else if (name == QLatin1String("corner")) {
        p.drawLine(QPointF(13.5, 4.0), QPointF(13.5, 13.5));
        p.drawLine(QPointF(4.0, 13.5), QPointF(13.5, 13.5));
        p.drawLine(QPointF(3.0, 3.0), QPointF(10.5, 10.5));
        p.drawLine(QPointF(6.5, 10.5), QPointF(10.5, 10.5));
        p.drawLine(QPointF(10.5, 6.5), QPointF(10.5, 10.5));
    } else if (name == QLatin1String("pin")) {
        p.drawRoundedRect(QRectF(4.5, 2.0, 7.0, 5.0), 1.0, 1.0);
        p.drawLine(QPointF(5.5, 7.0), QPointF(3.5, 10.0));
        p.drawLine(QPointF(10.5, 7.0), QPointF(12.5, 10.0));
        p.drawLine(QPointF(3.5, 10.0), QPointF(12.5, 10.0));
        p.drawLine(QPointF(8.0, 10.0), QPointF(8.0, 14.0));
    } else if (name == QLatin1String("pause")) {
        p.drawRoundedRect(QRectF(3.5, 2.5, 3.2, 11.0), 0.7, 0.7);
        p.drawRoundedRect(QRectF(9.3, 2.5, 3.2, 11.0), 0.7, 0.7);
    } else if (name == QLatin1String("autostart")) {
        p.drawArc(QRectF(2.0, 2.0, 12.0, 12.0), 38 * 16, 282 * 16);
        p.setBrush(QBrush(p.pen().color()));
        p.drawPolygon(QPolygonF{QPointF(10.7, 1.9), QPointF(14.0, 2.5), QPointF(12.1, 5.3)});
        p.setBrush(Qt::NoBrush);
    } else if (name == QLatin1String("size")) {
        p.drawLine(QPointF(3.0, 13.0), QPointF(13.0, 3.0));
        p.drawLine(QPointF(3.0, 8.5), QPointF(3.0, 13.0));
        p.drawLine(QPointF(7.5, 13.0), QPointF(3.0, 13.0));
        p.drawLine(QPointF(8.5, 3.0), QPointF(13.0, 3.0));
        p.drawLine(QPointF(13.0, 3.0), QPointF(13.0, 7.5));
    } else if (name == QLatin1String("web")) {
        p.drawEllipse(QPointF(8.0, 8.0), 6.0, 6.0);
        p.drawEllipse(QPointF(8.0, 8.0), 2.7, 6.0);
        p.drawLine(QPointF(2.3, 8.0), QPointF(13.7, 8.0));
    } else if (name == QLatin1String("todo")) {
        // 清单板：圆角板面 + 两行勾选
        p.drawRoundedRect(QRectF(2.0, 2.0, 12.0, 12.0), 2.0, 2.0);
        p.drawLine(QPointF(4.4, 5.6), QPointF(5.6, 6.8));
        p.drawLine(QPointF(5.6, 6.8), QPointF(7.4, 4.8));
        p.drawLine(QPointF(9.2, 5.8), QPointF(11.8, 5.8));
        p.drawLine(QPointF(4.4, 10.2), QPointF(5.6, 11.4));
        p.drawLine(QPointF(5.6, 11.4), QPointF(7.4, 9.4));
        p.drawLine(QPointF(9.2, 10.4), QPointF(11.8, 10.4));
    } else if (name == QLatin1String("application")) {
        p.drawRoundedRect(QRectF(2.0, 2.0, 12.0, 12.0), 2.0, 2.0);
        static constexpr double kDots[][2] = {{5.0, 5.0}, {11.0, 5.0}, {5.0, 11.0}, {11.0, 11.0}};
        for (const auto &dot : kDots)
            p.drawEllipse(QPointF(dot[0], dot[1]), 1.15, 1.15);
    } else if (name == QLatin1String("automation")) {
        p.drawLine(QPointF(4.0, 4.0), QPointF(11.8, 7.8));
        p.drawLine(QPointF(4.0, 12.0), QPointF(11.8, 8.2));
        p.drawEllipse(QPointF(3.5, 3.8), 2.0, 2.0);
        p.drawEllipse(QPointF(3.5, 12.2), 2.0, 2.0);
        p.drawEllipse(QPointF(12.5, 8.0), 2.0, 2.0);
    } else if (name == QLatin1String("clear")) {
        // 垃圾桶：桶盖提手 + 桶身
        p.drawLine(QPointF(3.0, 12.5), QPointF(13.0, 12.5));
        p.drawLine(QPointF(5.0, 12.5), QPointF(5.0, 5.0));
        p.drawLine(QPointF(11.0, 12.5), QPointF(11.0, 5.0));
        p.drawLine(QPointF(3.8, 5.0), QPointF(12.2, 5.0));
        p.drawLine(QPointF(6.0, 2.8), QPointF(10.0, 2.8));
    } else if (name == QLatin1String("search")) {
        p.drawEllipse(QPointF(6.5, 6.5), 4.5, 4.5);
        p.drawLine(QPointF(9.8, 9.8), QPointF(14.0, 14.0));
    } else if (name == QLatin1String("exit")) {
        p.drawLine(QPointF(3.0, 3.0), QPointF(13.0, 13.0));
        p.drawLine(QPointF(13.0, 3.0), QPointF(3.0, 13.0));
    } else {
        p.drawEllipse(QPointF(8.0, 8.0), 5.5, 5.5);  // 未知名：兜底圆圈
    }
}

}  // namespace

QStringList customIconSuffixes()
{
    return {QStringLiteral("png"),  QStringLiteral("jpg"),  QStringLiteral("jpeg"),
            QStringLiteral("webp"), QStringLiteral("bmp"),  QStringLiteral("gif"),
            QStringLiteral("tif"),  QStringLiteral("tiff")};
}

QString customIconFileError(const QString &path)
{
    const QFileInfo info(expandUser(path));
    if (!info.isFile())
        return QStringLiteral("请选择存在的图片文件");
    if (!customIconSuffixes().contains(info.suffix().toLower()))
        return QStringLiteral("仅支持 PNG、JPG、WebP、BMP、GIF 和 TIFF 图片");
    if (info.size() > kCustomIconMaxBytes)
        return QStringLiteral("图片文件不能超过 5 MB");
    QImageReader reader(info.filePath());
    if (!reader.canRead() || !reader.size().isValid())
        return QStringLiteral("图片内容无效或无法解码");
    return QString();
}

QIcon customFileIcon(const QString &path, const QString &display, int size, qreal dpr)
{
    if (!customIconFileError(path).isEmpty())
        return {};
    QImageReader reader(expandUser(path));
    const QImage image = reader.read();
    if (image.isNull())
        return {};
    const int pixels = qMax(1, qRound(size * dpr));
    const bool cover = display == QLatin1String("cover");
    const QImage scaled =
        image.scaled(pixels, pixels,
                     cover ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio,
                     Qt::SmoothTransformation);
    QImage canvas(pixels, pixels, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(QPointF(qRound((pixels - scaled.width()) / 2.0),
                              qRound((pixels - scaled.height()) / 2.0)),
                      scaled);
    painter.end();
    QPixmap pixmap = QPixmap::fromImage(canvas);
    pixmap.setDevicePixelRatio(dpr);
    return QIcon(pixmap);
}

bool hasGlyph(const QString &name)
{
    static const QSet<QString> kGlyphs = {
        QStringLiteral("chat"),       QStringLiteral("screen"),
        QStringLiteral("hide"),       QStringLiteral("update"),
        QStringLiteral("download"),   QStringLiteral("settings"),
        QStringLiteral("weather"),    QStringLiteral("play"),
        QStringLiteral("pet"),        QStringLiteral("interaction"),
        QStringLiteral("speed"),      QStringLiteral("physics"),
        QStringLiteral("character"),  QStringLiteral("corner"),
        QStringLiteral("pin"),        QStringLiteral("pause"),
        QStringLiteral("autostart"),  QStringLiteral("size"),
        QStringLiteral("web"),        QStringLiteral("todo"),
        QStringLiteral("application"), QStringLiteral("automation"),
        QStringLiteral("search"),     QStringLiteral("exit"),
        QStringLiteral("clear"),
    };
    return kGlyphs.contains(name);
}

QIcon vectorIcon(const QString &name, const QColor &stroke, int size, qreal dpr)
{
    const int pixels = qMax(1, qRound(size * dpr));
    QPixmap pixmap(pixels, pixels);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.scale(size / 16.0, size / 16.0);
    painter.setPen(QPen(stroke, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    drawGlyph(painter, name);
    painter.end();
    return QIcon(pixmap);
}

QColor strokeColor(bool dark)
{
    return QColor(dark ? QStringLiteral("#d6d6d6") : QStringLiteral("#595959"));
}

QIcon resolveIcon(const QString &actionId, const menulayout::IconOverride &icon,
                  const QColor &stroke, qreal dpr, int size)
{
    using Kind = menulayout::IconOverride::Kind;
    switch (icon.kind) {
    case Kind::None:
        return {};
    case Kind::Builtin:
        return vectorIcon(icon.name, stroke, size, dpr);  // 空名 / 未知名 → 兜底圆圈
    case Kind::File: {
        const QIcon custom = customFileIcon(icon.path, icon.display, size, dpr);
        if (!custom.isNull())
            return custom;
        break;  // 文件失效 → 回落默认图标
    }
    case Kind::Default:
        break;
    }
    const QString name = menulayout::defaultIconName(actionId);
    return name.isEmpty() ? QIcon() : vectorIcon(name, stroke, size, dpr);
}

}  // namespace pet::menuicons
