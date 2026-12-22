#pragma once

#include <QString>
#include <QStringList>

namespace pet::speech {

/// 语音文本处理（M3a）：与旧 Python `pet/chat_reply_voice.py` 逐字同口径。
///
/// 4.4.72 起的规则：括号里的动作 / 神态不是念出来的话；markdown 记号、代码块、
/// 链接目标、表格分隔线不进合成。桌宠先剥括号再切句，插件服务端再兜一层，
/// 两头算出的文本相同才命中同一份内容哈希缓存（键由插件按最终文本算）。
/// 纯函数、不依赖 Qt 的事件循环或网络，可单测。

/// 去掉括号里的动作（全角 / 半角括号、嵌套由内向外逐层剥；不配对的原样保留；
/// 方头括号【】不是舞台指示，不动）。括号后紧跟英文单词时补回一个空格。
QString stripActions(const QString &text);

/// 把一段 markdown 回复清成「能念」的纯文本：代码块 → 「代码略」占位、去图片、
/// 链接只留文字、去标题/引用/列表记号与表格分隔线、去强调记号与行内反引号、
/// 去尖括号标签、去括号舞台指示（行内代码里的括号不算）；折叠行内多余空白与空行。
QString cleanForSpeech(const QString &text);

/// 按句末标点切句（。！？!?；;…），单句超过 `maxChars` 再按就近标点软切、切不出才硬切。
/// 输入内部会先 `cleanForSpeech`；纯空白与纯标点碎片丢弃（整条都是动作时返回空列表）。
QStringList splitSentences(const QString &text, int maxChars = 80);

/// 朗读切句口径下的「最后一句」（空文本返回空串）。供语音绑定气泡比对尾巴。
QString tailSentence(const QString &text);

/// 给定字符是否属于「括号后不需要空格」集合（中日韩文字与全角标点、右括号等）。
bool noSpaceBefore(QChar ch);

}  // namespace pet::speech
