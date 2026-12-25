#include "core/BubbleText.h"

#include <QRegularExpression>
#include <QtGlobal>

namespace pet::bubbletext {

namespace {

const QRegularExpression &headingMark() {
    // 行首 0–3 个空白 + 1–6 个 # + 其后的空白（旧 Python：(?m)^\s{0,3}#{1,6}\s*）。
    static const QRegularExpression re(
        QStringLiteral("(?m)^\\s{0,3}#{1,6}\\s*"));
    return re;
}

const QRegularExpression &listMark() {
    // 行首列表符（- / * / + 后跟空白），仅多行情形下生效。
    static const QRegularExpression re(QStringLiteral("(?m)^\\s*[-*+]\\s+"));
    return re;
}

const QRegularExpression &emphasisMark() {
    // 强调 / 行内代码记号（* _ ` 的连续串）。
    static const QRegularExpression re(QStringLiteral("[*_`]+"));
    return re;
}

double clampScale(double scale) {
    // 旧 Python clamp_bubble_text_scale：钳 0.5–3.0，NaN / Inf 回退 1.0。
    if (!qIsFinite(scale))
        return 1.0;
    return qBound(0.5, scale, 3.0);
}

}  // namespace

QString normalize(const QString &text, bool keepBreaks) {
    QString value = text;
    value.replace(QStringLiteral("```"), QStringLiteral(" "));
    value.replace(headingMark(), QString());
    value.replace(listMark(), QString());
    value.replace(emphasisMark(), QString());
    if (!keepBreaks) {
        // QString::simplified 把所有空白（含换行）折成单空格并去首尾——与
        // re.sub(r"\s+", " ", value).strip() 同口径（空白集合都按 Unicode 判）。
        return value.simplified();
    }
    // 逐行压空白但保留 \n，并去掉空行。
    QStringList lines;
    const QStringList raw = value.split(QLatin1Char('\n'));
    lines.reserve(raw.size());
    for (const QString &line : raw) {
        const QString squeezed = line.simplified();
        if (!squeezed.isEmpty())
            lines.append(squeezed);
    }
    return lines.join(QLatin1Char('\n'));
}

int maxLines(const QString &text, bool keepBreaks) {
    return normalize(text, keepBreaks).size() <= 40 ? 3 : 6;
}

int columnForText(const QString &text, double scale) {
    const double factor = clampScale(scale);
    const int base = qRound(kColumn * factor);
    const int ceiling = qRound(kColumnMax * factor);
    const int length = normalize(text).size();
    if (length <= kColumnGrowthChars)
        return qMax(1, base);
    // 向上取整的线性放宽：再长 kColumnGrowthSpan 字到达上限。
    const qint64 grow = static_cast<qint64>(length - kColumnGrowthChars)
                        * (ceiling - base);
    const int grown = base + static_cast<int>((grow + kColumnGrowthSpan - 1)
                                              / kColumnGrowthSpan);
    return qMax(1, qMin(ceiling, grown));
}

int wrapWidth(int column, int slack) {
    return qMax(1, column - slack);
}

bool lineStartForbidden(QChar ch) {
    // 全角闭标点 + 半角闭标点；开引号不在其列（出现在行首是合法的）。
    static const QString forbidden = QStringLiteral("，。、；：？！…·～）】》」』”’,.;:!?)]}");
    return forbidden.contains(ch);
}

QStringList wrapLines(const QFontMetrics &metrics, const QString &value, int width,
                      bool keepBreaks) {
    QStringList lines;
    QString current;
    current.reserve(static_cast<int>(value.size()));
    for (int i = 0; i < value.size(); ++i) {
        const QChar ch = value.at(i);
        if (keepBreaks && ch == QLatin1Char('\n')) {
            lines.append(current);
            current.clear();
            continue;
        }
        // 代理对（emoji 等）是一个字：高低位不许被拆到两行。
        if (!current.isEmpty() && current.back().isHighSurrogate() && ch.isLowSurrogate()) {
            current.append(ch);
            continue;
        }
        if (!current.isEmpty() &&
            metrics.horizontalAdvance(current + ch) > width) {
            if (lineStartForbidden(ch) && current.size() > 1) {
                // 行首禁则：上一行末字符下沉，与闭标点同行，避免标点孤字行。
                lines.append(current.left(current.size() - 1));
                current = current.right(1) + ch;
            } else {
                lines.append(current);
                current = QString(ch);
            }
        } else {
            current.append(ch);
        }
    }
    if (!current.isEmpty())
        lines.append(current);
    if (keepBreaks) {
        // 去掉强制换行产生的空行，保留内容行的相对顺序。
        QStringList kept;
        kept.reserve(lines.size());
        for (const QString &line : lines) {
            if (!line.trimmed().isEmpty())
                kept.append(line);
        }
        return kept;
    }
    return lines;
}

QString elide(const QFontMetrics &metrics, const QString &text, int width, int maxLines,
              bool keepBreaks) {
    const QString value = normalize(text, keepBreaks);
    if (value.isEmpty())
        return QString();
    QStringList lines = wrapLines(metrics, value, width, keepBreaks);
    if (lines.size() > maxLines) {
        QString remainder;
        for (int i = maxLines; i < lines.size(); ++i)
            remainder += lines.at(i);
        while (lines.size() > maxLines)
            lines.removeLast();
        lines.last() = metrics.elidedText(lines.last() + remainder, Qt::ElideRight, width);
    }
    return lines.join(QLatin1Char('\n'));
}

QString truncate(const QString &text, int limit, const QString &suffix) {
    if (limit <= 0 || text.size() <= limit)
        return text;
    return text.left(limit) + suffix;
}

QStringList singlePage(const QFontMetrics &metrics, const QString &text, int width) {
    const QString value = normalize(text);
    if (value.isEmpty())
        return QStringList{QString()};
    return QStringList{wrapLines(metrics, value, width).join(QLatin1Char('\n'))};
}

QStringList paginate(const QFontMetrics &metrics, const QString &text, int width, int maxLines,
                     bool keepBreaks) {
    const QString value = normalize(text, keepBreaks);
    if (value.isEmpty())
        return {};
    const QStringList lines = wrapLines(metrics, value, width, keepBreaks);
    const int cap = qMax(1, maxLines);
    if (lines.size() <= cap)
        return QStringList{lines.join(QLatin1Char('\n'))};

    QList<QStringList> pages;
    for (int start = 0; start < lines.size(); start += cap)
        pages.append(lines.mid(start, cap));
    if (pages.size() >= 2 && pages.last().size() <= 2 && pages.at(pages.size() - 2).size() > 2) {
        // 孤行控制：末页只剩 1–2 行时从前一页匀一行过来（3+1 → 2+2、3+2 → 2+3）。
        QStringList &prev = pages[pages.size() - 2];
        QStringList &last = pages.last();
        last.prepend(prev.takeLast());
    }
    QStringList out;
    out.reserve(pages.size());
    for (const QStringList &page : pages)
        out.append(page.join(QLatin1Char('\n')));
    return out;
}

int pageDwellMs(const QString &page) {
    const int chars = page.size() - page.count(QLatin1Char('\n'));
    return qBound(kPageDwellMinMs, kPageDwellBaseMs + chars * kPageDwellPerCharMs,
                  kPageDwellMaxMs);
}

QList<int> pageDwellsMs(const QStringList &pages) {
    QList<int> dwells;
    dwells.reserve(pages.size());
    for (const QString &page : pages)
        dwells.append(pageDwellMs(page));
    if (dwells.size() > 1)
        dwells.last() += kPageReturnPauseMs;
    return dwells;
}

QString pageDots(int index, int total) {
    if (total <= 1)
        return QString();
    const int current = qBound(0, index, total - 1);
    QStringList dots;
    dots.reserve(total);
    // ● U+25CF / ○ U+25CB 不在 Latin-1 里，必须走 QChar（UTF-16 码元）构造。
    const QChar filled(0x25CF);
    const QChar hollow(0x25CB);
    for (int i = 0; i < total; ++i)
        dots.append(QString(i == current ? filled : hollow));
    return dots.join(QLatin1Char(' '));
}

}  // namespace pet::bubbletext
