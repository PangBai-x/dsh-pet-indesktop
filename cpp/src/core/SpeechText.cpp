#include "core/SpeechText.h"

#include <QRegularExpression>
#include <QStringView>
#include <QVector>

namespace pet::speech {

bool noSpaceBefore(QChar ch) {
    const ushort u = ch.unicode();
    if ((u >= 0x3000 && u <= 0x303f) || (u >= 0x4e00 && u <= 0x9fff) ||
        (u >= 0xff00 && u <= 0xffef) || (u >= 0x3040 && u <= 0x30ff) ||
        (u >= 0xac00 && u <= 0xd7af))
        return true;
    // 与旧版 `_NO_SPACE_BEFORE` 的标点部分逐字一致：。，！？、；：…“”‘’「」『』《》【】!?,.;:)]}>
    static const QString punct = QStringLiteral("。，！？、；：…“”‘’「」『』《》【】!?,.;:)]}>");
    return punct.contains(ch);
}

namespace {

//: 括号舞台指示：一段括号连同它前面的空白——全角 / 半角括号都认，内层括号不跨越
//: （由外层循环逐层剥）。与旧版 `_ACTION_PAREN` 逐字同口径。
const QRegularExpression &actionParen() {
    static const QRegularExpression re(QStringLiteral("\\s*[（(][^（）()]*[）)]"));
    return re;
}

//: 嵌套括号每轮至少消掉一层；上限只防病态输入（正常文本两三轮就收敛）。
constexpr int kActionStripMaxRounds = 16;

QString stripActionsOnce(const QString &source) {
    const QRegularExpression &re = actionParen();
    QString out;
    out.reserve(source.size());
    int last = 0;
    QRegularExpressionMatchIterator it = re.globalMatch(source);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += QStringView(source).mid(last, m.capturedStart() - last);
        // 括号后紧跟英文单词时补回一个空格（`Hello (waving) world` → `Hello world`）；
        // 其余位置（行尾 / 空白 / 中日韩文字 / 全角标点）不留空隙。
        const int end = m.capturedEnd();
        const bool atEnd = end >= source.size();
        const QChar after = atEnd ? QChar() : source.at(end);
        if (!atEnd && !after.isSpace() && !noSpaceBefore(after))
            out += QLatin1Char(' ');
        last = end;
    }
    out += QStringView(source).mid(last);
    return out;
}

void stashInlineCode(const QString &text, QString *out, QStringList *spans) {
    static const QRegularExpression re(QStringLiteral("`([^`]*)`"));
    QString result;
    result.reserve(text.size());
    int last = 0;
    QRegularExpressionMatchIterator it = re.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        result += QStringView(text).mid(last, m.capturedStart() - last);
        spans->append(m.captured(1));
        // 占位符：\x00 序号 \x00（与旧版 `_CODE_SLOT` 同形；QString 可含 NUL 字符）。
        result += QChar(0);
        result += QString::number(spans->size() - 1);
        result += QChar(0);
        last = m.capturedEnd();
    }
    result += QStringView(text).mid(last);
    *out = result;
}

QString restoreInlineCode(const QString &text, const QStringList &spans) {
    if (spans.isEmpty())
        return text;
    static const QRegularExpression re(QStringLiteral("\x00(\\d+)\x00"));
    QString out;
    out.reserve(text.size());
    int last = 0;
    QRegularExpressionMatchIterator it = re.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += QStringView(text).mid(last, m.capturedStart() - last);
        bool ok = false;
        const int index = m.captured(1).toInt(&ok);
        if (ok && index >= 0 && index < spans.size())
            out += spans.at(index);
        last = m.capturedEnd();
    }
    out += QStringView(text).mid(last);
    return out;
}

QString collapseLines(const QString &text) {
    static const QRegularExpression spaces(QStringLiteral("[ \\t]{2,}"));
    QString normalized = text;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    QStringList lines;
    const QStringList rawLines = normalized.split(QLatin1Char('\n'));
    for (const QString &line : rawLines) {
        QString collapsed = line;
        collapsed.replace(spaces, QStringLiteral(" "));
        collapsed = collapsed.trimmed();
        if (!collapsed.isEmpty())
            lines.append(collapsed);
    }
    return lines.join(QLatin1Char('\n')).trimmed();
}

void appendHardSplit(const QString &piece, int maxChars, QStringList *out) {
    // 硬切时的「就近切」位置：逗号、顿号、冒号、破折号、空格。
    static const QRegularExpression softBreak(QStringLiteral("[，,、：:\\u2014\\-—\\s]"));
    QString rest = piece;
    while (rest.size() > maxChars) {
        const QString window = rest.left(maxChars);
        int cut = -1;
        QRegularExpressionMatchIterator it = softBreak.globalMatch(window);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            cut = m.capturedEnd();
        }
        if (cut < 0 || cut < maxChars / 3)
            cut = maxChars;
        const QString chunk = rest.left(cut).trimmed();
        if (!chunk.isEmpty())
            out->append(chunk);
        rest = rest.mid(cut).trimmed();
    }
    if (!rest.isEmpty())
        out->append(rest);
}

}  // namespace

QString stripActions(const QString &text) {
    QString result = text;
    for (int round = 0; round < kActionStripMaxRounds; ++round) {
        const QString stripped = stripActionsOnce(result);
        if (stripped == result)
            break;
        result = stripped;
    }
    return result;
}

QString cleanForSpeech(const QString &text) {
    if (text.isEmpty())
        return QString();
    static const QRegularExpression codeBlock(QStringLiteral("```[\\s\\S]*?```|~~~[\\s\\S]*?~~~"));
    static const QRegularExpression image(QStringLiteral("!\\[[^\\]]*\\]\\([^)]*\\)"));
    static const QRegularExpression link(QStringLiteral("\\[([^\\]]+)\\]\\([^)]*\\)"));
    static const QRegularExpression tableRule(
        QStringLiteral("^[ \\t]*\\|?[ \\t]*:?-{2,}:?[ \\t]*(?:\\|[ \\t]*:?-{2,}:?[ \\t]*)+\\|?[ \\t]*$"),
        QRegularExpression::MultilineOption);
    static const QRegularExpression heading(QStringLiteral("^[ \\t]{0,3}#{1,6}[ \\t]*"),
                                            QRegularExpression::MultilineOption);
    static const QRegularExpression quote(QStringLiteral("^[ \\t]{0,3}>[ \\t]?"),
                                          QRegularExpression::MultilineOption);
    static const QRegularExpression bullet(
        QStringLiteral("^[ \\t]{0,3}(?:[-*+]|\\d{1,2}[.)])[ \\t]+"),
        QRegularExpression::MultilineOption);
    static const QRegularExpression emphasis(
        QStringLiteral("\\*\\*|__|~~|(?<!\\*)\\*(?!\\*)|(?<!_)_(?!_)"));
    static const QRegularExpression angleTag(QStringLiteral("<[^>\\n]{1,120}>"));

    QString result = text;
    result.replace(codeBlock, QStringLiteral(" 代码略 "));
    result.replace(image, QStringLiteral(" "));
    // 链接只留文字（`[文字](目标)` → `文字`）：手工替换，避免依赖 replace 的反向引用语法差异。
    {
        QString linked;
        linked.reserve(result.size());
        int last = 0;
        QRegularExpressionMatchIterator it = link.globalMatch(result);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            linked += QStringView(result).mid(last, m.capturedStart() - last);
            linked += m.captured(1);
            last = m.capturedEnd();
        }
        linked += QStringView(result).mid(last);
        result = linked;
    }
    QString stashed;
    QStringList spans;
    stashInlineCode(result, &stashed, &spans);
    result = stashed;
    result.replace(tableRule, QString());
    result.replace(heading, QString());
    result.replace(quote, QString());
    result.replace(bullet, QString());
    result.replace(emphasis, QString());
    result.replace(angleTag, QStringLiteral(" "));
    result = stripActions(result);
    result = restoreInlineCode(result, spans);
    return collapseLines(result);
}

QStringList splitSentences(const QString &text, int maxChars) {
    if (maxChars < 8)
        maxChars = 8;
    const QString cleaned = cleanForSpeech(text);
    if (cleaned.isEmpty())
        return {};
    static const QRegularExpression sentenceSplit(QStringLiteral("(?<=[。！？!?；;…])"));
    QStringList sentences;
    const QStringList rawPieces = cleaned.split(sentenceSplit);
    for (const QString &raw : rawPieces) {
        const QStringList paragraphs = raw.split(QLatin1Char('\n'));
        for (const QString &paragraph : paragraphs) {
            const QString piece = paragraph.trimmed();
            if (piece.isEmpty())
                continue;
            bool hasAlnum = false;
            for (const QChar ch : piece) {
                if (ch.isLetterOrNumber()) {
                    hasAlnum = true;
                    break;
                }
            }
            if (!hasAlnum)
                continue;  // 只有标点 / 装饰字符：不念
            appendHardSplit(piece, maxChars, &sentences);
        }
    }
    return sentences;
}

QString tailSentence(const QString &text) {
    const QStringList sentences = splitSentences(text);
    if (sentences.isEmpty())
        return cleanForSpeech(text).trimmed();
    return sentences.last();
}

}  // namespace pet::speech
