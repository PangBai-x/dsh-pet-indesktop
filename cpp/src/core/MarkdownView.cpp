#include "core/MarkdownView.h"

#include <QHash>
#include <QPair>
#include <QRegularExpression>
#include <QStringList>
#include <QTextDocument>
#include <QVector>

#include <algorithm>

namespace pet {
namespace mdview {
namespace {

using Span = QPair<int, int>;  // 半开区间 [start, end)

constexpr int kLinkTargetMaxChars = 2000;

const QString kMonoStyled = QStringLiteral(
    "font-family:'Consolas','Courier New',monospace; background-color:rgba(127,127,127,0.16);");
// 斜体 + 弱色：半透明灰在浅色/深色气泡里都比正文弱一档。整段（含括号）一起渲染。
const QString kActionStyle = QStringLiteral("font-style:italic; color:rgba(128,128,128,0.88);");

const QRegularExpression &fenceRe() {
    static const QRegularExpression re(QStringLiteral(R"(^\s{0,3}(`{3,}|~{3,}))"));
    return re;
}

const QRegularExpression &urlRe() {
    static const QRegularExpression re(
        QStringLiteral(
            R"((?:https?://|(?<![A-Za-z0-9.])www\.)[^\s<>，。、；：！？（）【】《》〈〉「」『』“”‘’…—～·`*]+)"),
        QRegularExpression::CaseInsensitiveOption);
    return re;
}

struct LineSlice {
    int start = 0;
    int end = 0;       // 含行尾换行（若有）
    QString text;      // 不含换行
};

QVector<LineSlice> splitLinesKeepEnds(const QString &text) {
    QVector<LineSlice> out;
    const int n = text.size();
    int pos = 0;
    while (pos < n) {
        const int nl = text.indexOf(QLatin1Char('\n'), pos);
        const int end = nl < 0 ? n : nl + 1;
        const int textEnd = nl < 0 ? n : nl;
        QString line = text.mid(pos, textEnd - pos);
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        out.append(LineSlice{pos, end, line});
        pos = end;
    }
    return out;
}

/// 行首围栏的 (字符, 长度, 行内剩余内容)；不是围栏行返回 false。
bool fenceMarker(const QString &line, QChar *ch = nullptr, int *length = nullptr,
                 QString *rest = nullptr) {
    const QRegularExpressionMatch m = fenceRe().match(line);
    if (!m.hasMatch())
        return false;
    const QString run = m.captured(1);
    if (ch != nullptr)
        *ch = run.at(0);
    if (length != nullptr)
        *length = run.size();
    if (rest != nullptr)
        *rest = line.mid(m.capturedEnd());
    return true;
}

bool isTableHeader(const QStringList &lines, int i) {
    if (i < 0 || i >= lines.size() - 1)
        return false;
    if (!lines.at(i).contains(QLatin1Char('|')))
        return false;
    static const QRegularExpression re(QStringLiteral(
        R"(^\s*\|?\s*:?-{3,}:?\s*(\|\s*:?-{3,}:?\s*)*\|?\s*$)"));
    return re.match(lines.at(i + 1)).hasMatch();
}

QVector<Span> mergeRanges(QVector<Span> ranges) {
    if (ranges.isEmpty())
        return {};
    std::sort(ranges.begin(), ranges.end(), [](const Span &a, const Span &b) {
        if (a.first != b.first)
            return a.first < b.first;
        return a.second < b.second;
    });
    QVector<Span> merged;
    merged.append(ranges.first());
    for (int i = 1; i < ranges.size(); ++i) {
        Span &last = merged.last();
        if (ranges.at(i).first <= last.second) {
            if (ranges.at(i).second > last.second)
                last.second = ranges.at(i).second;
        } else {
            merged.append(ranges.at(i));
        }
    }
    return merged;
}

/// `spans` 已按起点升序：双指针判断每个区间是否与任一 `ranges` 相交。
QVector<bool> intersectFlags(const QVector<Span> &spans, const QVector<Span> &ranges) {
    const QVector<Span> merged = mergeRanges(ranges);
    QVector<bool> flags;
    flags.reserve(spans.size());
    int index = 0;
    for (const Span &span : spans) {
        while (index < merged.size() && merged.at(index).second <= span.first)
            ++index;
        flags.append(index < merged.size() && merged.at(index).first < span.second);
    }
    return flags;
}

/// 围栏代码块的字符区间（单遍状态机：同字符、长度不小于开启围栏、行尾无内容才收尾）。
QVector<Span> fencedRanges(const QString &text) {
    QVector<Span> ranges;
    const QVector<LineSlice> lines = splitLinesKeepEnds(text);
    bool inFence = false;
    QChar fenceChar;
    int fenceLen = 0;
    int fenceStart = 0;
    for (const LineSlice &line : lines) {
        QChar ch;
        int len = 0;
        QString rest;
        const bool marker = fenceMarker(line.text, &ch, &len, &rest);
        if (!inFence) {
            if (marker) {
                inFence = true;
                fenceChar = ch;
                fenceLen = len;
                fenceStart = line.start;
            }
        } else if (marker && ch == fenceChar && len >= fenceLen && rest.trimmed().isEmpty()) {
            ranges.append(Span(fenceStart, line.end));
            inFence = false;
        }
    }
    if (inFence)
        ranges.append(Span(fenceStart, text.size()));
    return ranges;
}

QVector<Span> inlineCodeRanges(const QString &text) {
    static const QRegularExpression re(QStringLiteral("`[^`\\n]*`"));
    QVector<Span> ranges;
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        ranges.append(Span(m.capturedStart(), m.capturedEnd()));
    }
    return ranges;
}

bool isIndentLine(const QString &line) {
    return line.startsWith(QStringLiteral("    ")) || line.startsWith(QLatin1Char('\t'));
}

/// 缩进代码块（四空格/Tab）：块的上一行是空行或文首；块内允许空行；
/// 与围栏区间相交的候选整段放弃（围栏口径优先）。
QVector<Span> indentedCodeRanges(const QString &text, const QVector<Span> &fenced) {
    QVector<Span> ranges;
    const QVector<LineSlice> lines = splitLinesKeepEnds(text);
    const auto inFenced = [&fenced](int start, int end) {
        for (const Span &s : fenced) {
            if (s.first < end && start < s.second)
                return true;
        }
        return false;
    };
    int index = 0;
    const int total = lines.size();
    while (index < total) {
        if (!isIndentLine(lines.at(index).text)) {
            ++index;
            continue;
        }
        const bool prevBlank = index == 0 || lines.at(index - 1).text.trimmed().isEmpty();
        const int start = lines.at(index).start;
        if (!prevBlank || inFenced(start, lines.at(index).end)) {
            ++index;
            continue;
        }
        int cursor = index;
        int lastContent = index;
        while (cursor < total) {
            const QString current = lines.at(cursor).text;
            if (isIndentLine(current)) {
                lastContent = cursor;
                ++cursor;
            } else if (current.trimmed().isEmpty()) {
                ++cursor;  // 可能是块内空行，先看后面还有没有缩进行
            } else {
                break;
            }
        }
        const int end = lines.at(lastContent).end;
        if (!inFenced(start, end))
            ranges.append(Span(start, end));
        index = std::max(cursor, index + 1);
    }
    return ranges;
}

QVector<Span> codeRanges(const QString &text) {
    const QVector<Span> fenced = fencedRanges(text);
    QVector<Span> ranges = fenced;
    ranges += indentedCodeRanges(text, fenced);
    ranges += inlineCodeRanges(text);
    return ranges;
}

struct LinkRanges {
    QVector<Span> targets;
    QVector<Span> labels;
};

/// 单遍扫描链接目标 `](...)` 与链接标签 `[...](` 区间（目标内成对括号靠栈配对）。
LinkRanges linkRanges(const QString &text) {
    LinkRanges out;
    QVector<int> brackets;
    QVector<int> parens;
    for (int i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        if (ch == QLatin1Char('[')) {
            brackets.append(i);
        } else if (ch == QLatin1Char(']')) {
            if (brackets.isEmpty())
                continue;
            const int labelStart = brackets.takeLast();
            if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('('))
                out.labels.append(Span(labelStart, i + 2));
        } else if (ch == QLatin1Char('(')) {
            parens.append(i);
        } else if (ch == QLatin1Char(')')) {
            if (parens.isEmpty())
                continue;
            const int opening = parens.takeLast();
            if (opening > 0 && text.at(opening - 1) == QLatin1Char(']')) {
                const int start = opening - 1;
                const int end = i + 1;
                if (end - start <= kLinkTargetMaxChars)
                    out.targets.append(Span(start, end));
            }
        } else if (ch == QLatin1Char('\n')) {
            parens.clear();  // 链接目标不跨行
        }
    }
    std::sort(out.targets.begin(), out.targets.end());
    std::sort(out.labels.begin(), out.labels.end());
    return out;
}

/// 剪掉 URL 末尾不属于链接的字符（右括号按配平决定）。
QString trimUrl(const QString &url) {
    int end = url.size();
    int opens = url.count(QLatin1Char('('));
    int closes = url.count(QLatin1Char(')'));
    static const QString trailing = QStringLiteral(".,;:!?\"'`*_]}>~》」】");
    while (end > 0) {
        const QChar last = url.at(end - 1);
        if (trailing.contains(last)) {
            --end;
        } else if (last == QLatin1Char(')') && closes > opens) {
            --closes;
            --end;
        } else {
            break;
        }
    }
    return url.left(end);
}

QVector<Span> urlRanges(const QString &text) {
    QVector<Span> ranges;
    auto it = urlRe().globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        const QString url = trimUrl(m.captured());
        if (!url.isEmpty())
            ranges.append(Span(m.capturedStart(), m.capturedStart() + url.size()));
    }
    return ranges;
}

/// 把所有裸 URL 包成 `<...>`，交给 md4c 当显式 autolink 解析。
QString autolinkBareUrls(const QString &text) {
    const LinkRanges links = linkRanges(text);
    QVector<Span> protectedRanges = codeRanges(text);
    protectedRanges += links.targets;
    protectedRanges += links.labels;

    struct Candidate {
        int start;
        int end;
        QString url;
    };
    QVector<Span> spans;
    QVector<Candidate> candidates;
    auto it = urlRe().globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        const QString url = trimUrl(m.captured());
        if (url.isEmpty())
            continue;
        const int start = m.capturedStart();
        const int end = start + url.size();
        spans.append(Span(start, end));
        candidates.append(Candidate{start, end, url});
    }
    if (spans.isEmpty())
        return text;
    const QVector<bool> blocked = intersectFlags(spans, protectedRanges);
    struct Edit {
        int start;
        int end;
        QString url;
    };
    QVector<Edit> edits;
    for (int i = 0; i < candidates.size(); ++i) {
        if (blocked.at(i))
            continue;
        const Candidate &c = candidates.at(i);
        if (c.start > 0 && text.at(c.start - 1) == QLatin1Char('<') && c.end < text.size() &&
            text.at(c.end) == QLatin1Char('>'))
            continue;  // 已经是 <url> 形式，绝不二次包裹
        QString url = c.url;
        const QString lower = url.toLower();
        if (!lower.startsWith(QStringLiteral("http://")) &&
            !lower.startsWith(QStringLiteral("https://")))
            url = QStringLiteral("https://") + url;
        edits.append(Edit{c.start, c.end, url});
    }
    if (edits.isEmpty())
        return text;
    QString out;
    int last = 0;
    for (const Edit &e : edits) {
        out += text.mid(last, e.start - last);
        out += QStringLiteral("<") + e.url + QStringLiteral(">");
        last = e.end;
    }
    out += text.mid(last);
    return out;
}

/// 配对括号返回动作段候选（一层嵌套取外层；两层以上只取最内层叶子）。
QVector<Span> actionCandidates(const QString &text) {
    struct Frame {
        int start;
        bool hasChild;
        bool hasGrandchild;
    };
    QVector<Frame> fullWidth;  // （）
    QVector<Frame> halfWidth;  // ()
    QVector<Span> candidates;
    for (int i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        if (ch == QChar(0xFF08)) {  // （
            fullWidth.append(Frame{i, false, false});
            continue;
        }
        if (ch == QLatin1Char('(')) {
            halfWidth.append(Frame{i, false, false});
            continue;
        }
        QVector<Frame> *stack = nullptr;
        if (ch == QChar(0xFF09))  // ）
            stack = &fullWidth;
        else if (ch == QLatin1Char(')'))
            stack = &halfWidth;
        if (stack == nullptr || stack->isEmpty())
            continue;
        const Frame frame = stack->takeLast();
        const int end = i + 1;
        if (end - frame.start <= 2)  // 空括号不是动作段，也不能算父区间的子层
            continue;
        if (!stack->isEmpty()) {
            Frame &parent = (*stack)[stack->size() - 1];
            parent.hasChild = true;
            if (frame.hasChild)
                parent.hasGrandchild = true;
        } else if (!frame.hasGrandchild) {
            candidates.append(Span(frame.start, end));
        }
        if (!frame.hasChild && !stack->isEmpty())
            candidates.append(Span(frame.start, end));
    }
    return candidates;
}

/// 候选区间是否与行内代码**部分**相交（行内代码完整落在候选区间内不算）。
QVector<bool> partialInlineFlags(const QVector<Span> &candidates,
                                 const QVector<Span> &inlineSpans) {
    QVector<bool> flags;
    flags.fill(false, candidates.size());
    if (candidates.isEmpty() || inlineSpans.isEmpty())
        return flags;
    QVector<Span> endpoints;  // (position, index)
    endpoints.reserve(candidates.size() * 2);
    for (int i = 0; i < candidates.size(); ++i) {
        endpoints.append(Span(candidates.at(i).first, i));
        endpoints.append(Span(candidates.at(i).second, i));
    }
    std::sort(endpoints.begin(), endpoints.end());
    QVector<Span> ordered = inlineSpans;
    std::sort(ordered.begin(), ordered.end());
    int pointer = 0;
    for (const Span &ep : endpoints) {
        const int position = ep.first;
        const int index = ep.second;
        while (pointer < ordered.size() && ordered.at(pointer).second <= position)
            ++pointer;
        if (pointer < ordered.size()) {
            const Span &span = ordered.at(pointer);
            if (span.first < position && position < span.second)
                flags[index] = true;
        }
    }
    return flags;
}

/// 动作段区间：先按有效性过滤候选，再裁成两两不相交。
QVector<Span> actionRanges(const QString &text) {
    QVector<Span> candidates = actionCandidates(text);
    if (candidates.isEmpty())
        return {};
    // 交叉嵌套（`(a （b) c）`）按 (start, -end) 排序后先出现且更长者胜。
    std::sort(candidates.begin(), candidates.end(), [](const Span &a, const Span &b) {
        if (a.first != b.first)
            return a.first < b.first;
        return a.second > b.second;
    });
    const QVector<Span> fenced = fencedRanges(text);
    QVector<Span> protectedRanges = fenced;
    protectedRanges += indentedCodeRanges(text, fenced);
    protectedRanges += linkRanges(text).targets;
    protectedRanges += urlRanges(text);
    const QVector<bool> blocked = intersectFlags(candidates, protectedRanges);
    const QVector<bool> partial = partialInlineFlags(candidates, inlineCodeRanges(text));
    QVector<Span> spans;
    int lastEnd = -1;
    for (int i = 0; i < candidates.size(); ++i) {
        if (blocked.at(i) || partial.at(i))
            continue;
        const Span &span = candidates.at(i);
        if (span.first >= lastEnd) {
            spans.append(span);
            lastEnd = span.second;
        }
    }
    return spans;
}

struct TokenizedText {
    QString text;
    QString prefix;
    QVector<QPair<QString, QString>> replacements;
};

/// 把动作段换成占位 token，交给 Markdown 解析后再还原成带样式富文本。
TokenizedText tokenizeActions(const QString &text) {
    const QVector<Span> spans = actionRanges(text);
    if (spans.isEmpty())
        return TokenizedText{text, QString(), {}};
    const QChar sep(0x2063);
    QString prefix(QChar(0x2063));
    prefix += QStringLiteral("AR");
    while (text.contains(prefix))
        prefix += sep;  // 正文恰好含 token 前缀时继续加长，绝不误还原
    TokenizedText out;
    out.prefix = prefix;
    QString outText;
    int last = 0;
    for (int i = 0; i < spans.size(); ++i) {
        const Span &span = spans.at(i);
        const QString token = prefix + QString::number(i) + sep;
        outText += text.mid(last, span.first - last);
        outText += token;
        out.replacements.append(qMakePair(token, text.mid(span.first, span.second - span.first)));
        last = span.second;
    }
    outText += text.mid(last);
    out.text = outText;
    return out;
}

/// 只转义 & < >（动作段内其余字符含引号按字面显示）。
QString escapeMinimal(const QString &text) {
    QString out;
    out.reserve(text.size() + 8);
    for (const QChar ch : text) {
        if (ch == QLatin1Char('&'))
            out += QStringLiteral("&amp;");
        else if (ch == QLatin1Char('<'))
            out += QStringLiteral("&lt;");
        else if (ch == QLatin1Char('>'))
            out += QStringLiteral("&gt;");
        else
            out += ch;
    }
    return out;
}

/// 动作段内的最小行内解析：`` `x` `` → 等宽 `<code>`，`**x**` → `<strong>`。
QString renderActionInline(const QString &text) {
    const QString escaped = escapeMinimal(text);
    static const QRegularExpression re(QStringLiteral(R"((`[^`\n]*`|\*\*[^*\n]+\*\*))"));
    QString out;
    int last = 0;
    auto it = re.globalMatch(escaped);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += escaped.mid(last, m.capturedStart() - last);
        const QString token = m.captured();
        if (token.startsWith(QLatin1Char('`'))) {
            out += QStringLiteral("<code style=\"") + kMonoStyled + QStringLiteral("\">") +
                   token.mid(1, token.size() - 2) + QStringLiteral("</code>");
        } else {
            out += QStringLiteral("<strong>") + token.mid(2, token.size() - 4) +
                   QStringLiteral("</strong>");
        }
        last = m.capturedEnd();
    }
    out += escaped.mid(last);
    return out.replace(QLatin1Char('\n'), QStringLiteral("<br />"));
}

/// 单遍还原所有动作 token，避免逐个替换退化成 O(k·n)。
QString restoreActions(const QString &html, const QString &prefix,
                       const QVector<QPair<QString, QString>> &replacements) {
    if (replacements.isEmpty())
        return html;
    QHash<QString, QString> mapping;
    for (const auto &pair : replacements)
        mapping.insert(pair.first, pair.second);
    const QRegularExpression re(QRegularExpression::escape(prefix) + QStringLiteral("\\d+") +
                                QChar(0x2063));
    QString out;
    int last = 0;
    auto it = re.globalMatch(html);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += html.mid(last, m.capturedStart() - last);
        const QString token = m.captured();
        const auto found = mapping.constFind(token);
        if (found != mapping.constEnd()) {
            out += QStringLiteral("<span style=\"") + kActionStyle + QStringLiteral("\">") +
                   renderActionInline(found.value()) + QStringLiteral("</span>");
        } else {
            out += token;
        }
        last = m.capturedEnd();
    }
    out += html.mid(last);
    return out;
}

}  // namespace

QString preserveLineBreaks(const QString &text) {
    const QStringList lines = text.split(QLatin1Char('\n'));
    QStringList out;
    bool inFence = false;
    QChar fenceChar;
    int fenceLen = 0;
    for (int i = 0; i < lines.size(); ++i) {
        QString line = lines.at(i);
        QChar ch;
        int len = 0;
        QString rest;
        const bool marker = fenceMarker(line, &ch, &len, &rest);
        if (!inFence) {
            if (marker != false) {
                inFence = true;
                fenceChar = ch;
                fenceLen = len;
                out.append(line);
                continue;
            }
        } else {
            if (marker && ch == fenceChar && len >= fenceLen && rest.trimmed().isEmpty())
                inFence = false;
            out.append(line);
            continue;
        }
        if (isTableHeader(lines, i) && !out.isEmpty() && !out.last().trimmed().isEmpty() &&
            !out.last().contains(QLatin1Char('|')))
            out.append(QString());
        const QString nxt = i + 1 < lines.size() ? lines.at(i + 1) : QString();
        if (!line.trimmed().isEmpty() && !nxt.trimmed().isEmpty() && !fenceMarker(nxt) &&
            !isTableHeader(lines, i + 1) && !line.endsWith(QStringLiteral("  ")) &&
            !line.endsWith(QLatin1Char('\\')))
            line += QStringLiteral("  ");
        out.append(line);
    }
    return out.join(QLatin1Char('\n'));
}

QString markdownToHtml(const QString &text, const QString &linkColor) {
    // 裸 URL 先包成 <...> 再解析：Qt 的自动链接在中文/全角标点后不生效，不包会断链。
    const QString source = autolinkBareUrls(text);
    const TokenizedText tok = tokenizeActions(source);
    QTextDocument doc;
    const QTextDocument::MarkdownFeatures features =
        QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub) |
        QTextDocument::MarkdownNoHTML;
    doc.setMarkdown(preserveLineBreaks(tok.text), features);
    QString html = doc.toHtml();
    const int bodyPos = html.indexOf(QStringLiteral("<body"));
    if (bodyPos > 0) {
        const QString head = html.left(bodyPos);
        QString body = html.mid(bodyPos);
        static const QRegularExpression bodyStyle(QStringLiteral("<body style=\"[^\"]*\">"));
        body.replace(bodyStyle, QStringLiteral("<body>"));
        // 去掉文档级字体后，正文里剩下的 font-family 只来自代码片段（Qt 按平台写入
        // 不同的等宽族名），统一换成等宽字体 + 浅底色。
        static const QRegularExpression fontDecl(QStringLiteral("font-family:'[^']*';"));
        body.replace(fontDecl, kMonoStyled);
        // 聊天气泡里标题缩一档，避免 h1 比正文大太多。
        static const QRegularExpression headingRe(QStringLiteral("font-size:(xx-large|x-large);"));
        {
            QString out;
            int last = 0;
            auto it = headingRe.globalMatch(body);
            while (it.hasNext()) {
                const QRegularExpressionMatch m = it.next();
                out += body.mid(last, m.capturedStart() - last);
                out += QStringLiteral("font-size:") +
                       (m.captured(1) == QLatin1String("xx-large")
                            ? QStringLiteral("x-large")
                            : QStringLiteral("large")) +
                       QLatin1Char(';');
                last = m.capturedEnd();
            }
            out += body.mid(last);
            body = out;
        }
        static const QRegularExpression linkColorRe(
            QStringLiteral(R"((<a href="[^"]*">)<span style=" color:#[0-9a-fA-F]{6};">)"));
        body.replace(linkColorRe,
                     QStringLiteral("\\1<span style=\" color:") + linkColor + QStringLiteral(";\">"));
        html = head + body;
    }
    return restoreActions(html, tok.prefix, tok.replacements);
}

}  // namespace mdview
}  // namespace pet
