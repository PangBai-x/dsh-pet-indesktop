#include "core/FileInterpret.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStringDecoder>

#include "core/Feeding.h"

namespace pet::fileinterpret {

namespace {

const QSet<QString> &textExtensions() {
    static const QSet<QString> set{
        QStringLiteral("txt"), QStringLiteral("md"), QStringLiteral("json"), QStringLiteral("csv"),
        QStringLiteral("log"), QStringLiteral("yaml"), QStringLiteral("yml"), QStringLiteral("xml"),
        QStringLiteral("py"), QStringLiteral("js"), QStringLiteral("ts"), QStringLiteral("jsx"),
        QStringLiteral("tsx"), QStringLiteral("html"), QStringLiteral("css"), QStringLiteral("sql"),
        QStringLiteral("sh"), QStringLiteral("bat"), QStringLiteral("ps1"), QStringLiteral("ini"),
        QStringLiteral("toml"), QStringLiteral("cfg"), QStringLiteral("conf"), QStringLiteral("java"),
        QStringLiteral("c"), QStringLiteral("h"), QStringLiteral("cpp"), QStringLiteral("go"),
        QStringLiteral("rs"), QStringLiteral("rb")};
    return set;
}

const QSet<QString> &imageExtensions() {
    static const QSet<QString> set{QStringLiteral("png"), QStringLiteral("jpg"),
                                   QStringLiteral("jpeg"), QStringLiteral("webp"),
                                   QStringLiteral("gif")};
    return set;
}

}  // namespace

bool isInterpretableTextFile(const QString &path) {
    return textExtensions().contains(QFileInfo(path).suffix().toLower());
}

bool isSupportedImageFile(const QString &path) {
    return imageExtensions().contains(QFileInfo(path).suffix().toLower());
}

QString interpretInstruction() {
    return QStringLiteral("请解读以上文件内容：先用两三句话概括它是什么、讲什么，再列出关键信息点；"
                          "如果内容读不懂或像乱码，就直说。");
}

QString collectTruncatedSuffix(int count) {
    return QStringLiteral("（文件太多，只收了前 %1 个）").arg(qMax(0, count));
}

QStringList collectInterpretable(const QStringList &paths, bool *truncated) {
    feeding::ScanBudget budget;
    QStringList result;
    QSet<QString> seen;
    for (const QString &raw : paths) {
        const QString path = QDir::cleanPath(raw);
        if (seen.contains(path))
            continue;
        seen.insert(path);
        if (!isInterpretableTextFile(path))
            continue;  // 后缀不符不记账（不产生 syscall）
        if (!budget.account())
            break;
        if (QFileInfo(path).isFile())
            result.append(path);
    }
    if (truncated != nullptr)
        *truncated = budget.truncated;
    return result;
}

Bundle buildRequest(const QStringList &paths, int maxChars) {
    Bundle bundle;
    int remaining = qMax(0, maxChars);
    QStringList parts;
    for (const QString &path : paths) {
        const QFileInfo info(path);
        const QString name = info.fileName().isEmpty() ? path : info.fileName();
        bundle.files.append(name);
        if (remaining <= 0) {
            bundle.skipped.append(name);
            continue;
        }
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            bundle.skipped.append(name);
            continue;
        }
        // 有界读取：最多读 remaining*4 字节（UTF-8 单字符最多 4 字节），不整文件读入。
        const QByteArray raw = file.read(static_cast<qint64>(remaining) * 4 + 4);
        const bool moreBytes = !file.atEnd();
        QStringDecoder decoder(QStringDecoder::Utf8);
        QString text = decoder(raw);
        if (text.trimmed().isEmpty()) {
            bundle.skipped.append(name);
            continue;
        }
        bool truncated = false;
        if (text.size() > remaining) {
            text = text.left(remaining);
            truncated = true;
        } else if (moreBytes) {
            truncated = true;
        }
        const int used = text.size();
        if (truncated) {
            text += QStringLiteral("\n…（已截断，超出单次解读预算）");
            remaining = 0;
        } else {
            remaining -= used;
        }
        bundle.chars += used;
        parts.append(QStringLiteral("【文件：%1】\n```\n%2\n```").arg(name, text));
    }
    if (parts.isEmpty())
        return bundle;

    QStringList lines;
    lines.append(QStringLiteral("本次拖入的文件：%1")
                     .arg(bundle.files.isEmpty() ? QStringLiteral("（无）")
                                                 : bundle.files.join(QStringLiteral("、"))));
    if (!bundle.skipped.isEmpty()) {
        lines.append(QStringLiteral("以下文件超出预算，本次未读取：%1")
                         .arg(bundle.skipped.join(QStringLiteral("、"))));
    }
    lines.append(QString());
    lines.append(parts.join(QStringLiteral("\n\n")));
    lines.append(QString());
    lines.append(interpretInstruction());
    bundle.userText = lines.join(QLatin1Char('\n'));
    return bundle;
}

}  // namespace pet::fileinterpret
