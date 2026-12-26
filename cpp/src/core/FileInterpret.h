#pragma once

#include <QSet>
#include <QString>
#include <QStringList>

namespace pet {

/// 聊天窗附件口径（对齐旧版 `pet/chat/widgets.py:69-73`）：图片+文本合计 ≤10、
/// 图片单张 ≤10 MB、图片总字节 ≤20 MB、文本总长 ≤20 万字符。
/// 与文件解读的 `fileinterpret::kMaxImagesPerMessage`（5 张）是两套独立预算。
inline constexpr int kMaxChatAttachments = 10;
inline constexpr int kMaxChatImageBytes = 10 * 1024 * 1024;
inline constexpr int kMaxChatImageTotalBytes = 20 * 1024 * 1024;
inline constexpr int kMaxChatTextChars = 200000;

/// 聊天窗附件支持的文本后缀（与旧版 `_TEXT_EXTENSIONS` 一致）。
inline const QSet<QString> &chatTextExtensions() {
    static const QSet<QString> set{
        QStringLiteral("txt"),  QStringLiteral("md"),   QStringLiteral("json"),
        QStringLiteral("csv"),  QStringLiteral("py"),   QStringLiteral("log"),
        QStringLiteral("yaml"), QStringLiteral("yml"),  QStringLiteral("xml")};
    return set;
}

}  // namespace pet

namespace pet::fileinterpret {

/// 单次文件解读的文本内容预算（字符）。插件对单条消息 text 上限 20,000 字符
/// （`chat.ts` MAX_TEXT），这里给文件内容留 18,000，其余留给清单/代码块/指令。
inline constexpr int kMaxContentChars = 18000;
/// 插件附件上限：单张 10 MiB、单条最多 5 张（`model.ts` 常量）。
inline constexpr int kMaxImageBytes = 10 * 1024 * 1024;
inline constexpr int kMaxImagesPerMessage = 5;

bool isInterpretableTextFile(const QString &path);
bool isSupportedImageFile(const QString &path);
QString interpretInstruction();

struct Bundle {
    QString userText;      ///< 可直接发给 pet-files 会话的完整 user 文本（空 = 无可读内容）
    QStringList files;     ///< 拖入的文本文件显示名
    QStringList skipped;   ///< 超出预算或读不出而被跳过的文件名
    int chars = 0;         ///< 实际读入的正文字符数

    bool ok() const { return !userText.isEmpty(); }
};

/// 顺序有界读取文本文件，拼装「文件清单 + 内容 + 解读指令」（口径对齐旧 Python
/// `pet/file_interpret/__init__.py`）。预算耗尽后的文件记入 skipped；读不出/空文本也记入。
Bundle buildRequest(const QStringList &paths, int maxChars = kMaxContentChars);

}  // namespace pet::fileinterpret
