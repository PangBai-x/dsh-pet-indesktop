#pragma once

#include <QString>

namespace pet {
namespace mdview {

/// 段落内单个换行改成硬换行（行尾两个空格）；围栏代码块内原样保留。
/// 表格紧跟在文字行后面时补一个空行（md4c 不允许表格打断段落）。
/// 移植自旧版 `pet/chat/markdown_view.py::preserve_line_breaks`（M4-T31）。
QString preserveLineBreaks(const QString &text);

/// AI 助手回复的 Markdown → Qt 富文本（GitHub 方言 + 禁原始 HTML）。
///
/// 口径对齐旧版 `pet/chat/markdown_view.py`：
/// - 用 Qt 自带 md4c（QTextDocument::setMarkdown）解析，不引入第三方依赖；
/// - `MarkdownNoHTML`：模型输出里的原始 HTML 按字面显示，不渲染；
/// - 单换行保留为换行（代码块内不处理）；
/// - 去掉文档级字体，让气泡沿用聊天窗 QSS 的字体字号；代码换等宽字体 + 浅底；
///   标题缩一档（xx-large → x-large，x-large → large）；
/// - 裸 URL 显式包成 `<...>`（Qt 的自动链接在中文/全角标点后不生效）；
/// - 场景扮演的动作段（全角（）或半角 () 整段包裹）解析前换 token，解析后
///   还原成斜体弱色（`font-style:italic; color:rgba(128,128,128,0.88);`）。
///
/// 只用于助手回复；用户消息与落盘原文不走这里（旧版口径）。
QString markdownToHtml(const QString &text,
                       const QString &linkColor = QStringLiteral("#3994ff"));

}  // namespace mdview
}  // namespace pet
