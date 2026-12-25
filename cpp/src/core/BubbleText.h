#pragma once

#include <QFontMetrics>
#include <QList>
#include <QString>
#include <QStringList>

namespace pet::bubbletext {

/// 头顶气泡的纯文本函数（旧 Python `speech_bubble_text.py` 口径）：规整 / 逐字换行
/// （避头尾）/ 行数上限 / 省略 / 分页 / 逐页停留 / 页码圆点。
///
/// 与 `ui/SpeechBubble` 的依赖方向：气泡依赖本头文件，本头文件不认识任何控件。
/// 换行一律**逐字**进行并用整数 `horizontalAdvance` 累加——绘制侧必须直接画这里
/// 给出的行，不能再让 Qt 按分数宽度二次排版（两者可以差一个字，行尾会被切掉）。

/// 基础列宽（短文案），也是气泡整体宽度的由来。
constexpr int kColumn = 240;
/// 长文案列宽上限：加宽换来每行装更多字，总行数 / 翻页次数一起下降。
constexpr int kColumnMax = 360;
constexpr int kColumnGrowthChars = 60;   ///< 超过这个字数才开始放宽
constexpr int kColumnGrowthSpan = 100;   ///< 再长 100 字到达列宽上限
/// 换行预算相对列宽的余量：吸收整数累加与绘制时分数宽度的亚像素差。
constexpr int kSlack = 4;

/// 逐页停留：基础停留 + 每字阅读时长，钳在 [min, max]。
constexpr int kPageDwellBaseMs = 1200;
constexpr int kPageDwellPerCharMs = 60;
constexpr int kPageDwellMinMs = 2500;
constexpr int kPageDwellMaxMs = 8000;
/// 多页气泡末页多压一拍「回首页」停顿。
constexpr int kPageReturnPauseMs = 800;

/// 把模型味的 Markdown 收成紧凑的纯文本：去围栏 / 行首标题号 / 行首列表符 /
/// 强调记号，再把空白（含换行）折叠成单空格。``keepBreaks=true`` 时保留调用方
/// 自己写好的换行（「标题一行 + 内容一行」这类固定分行），只压行内多余空白。
QString normalize(const QString &text, bool keepBreaks = false);

/// 气泡行数上限：规整后 ≤40 字给 3 行，否则 6 行。
int maxLines(const QString &text, bool keepBreaks = false);

/// 按文案长度选文本列宽：≤60 字保持基础列宽，之后逐步放宽、上限 `kColumnMax`；
/// ``scale`` 是「气泡文字大小」系数（列宽等比缩放，非法值回退 1.0）。
int columnForText(const QString &text, double scale = 1.0);

/// 换行预算 = 列宽 − 余量（至少 1px）。
int wrapWidth(int column, int slack = kSlack);

/// 闭标点不允许出现在行首（避头尾禁则）：逐字换行时新行首字符落在本集合内，
/// 就把上一行的末字符拉下来陪它——否则长句末尾的「！」会独占一行。
bool lineStartForbidden(QChar ch);

/// 逐字换行（避头尾）：``width`` 是换行预算；``keepBreaks=true`` 时 `\n` 是强制换行。
QStringList wrapLines(const QFontMetrics &metrics, const QString &value, int width,
                      bool keepBreaks = false);

/// 折成至多 ``maxLines`` 行，其余右省略（末行带「…」）。
QString elide(const QFontMetrics &metrics, const QString &text, int width, int maxLines,
              bool keepBreaks = false);

/// 源头截断：超过 ``limit`` 字硬截断并追加 ``suffix``（默认「…」）；``limit <= 0`` 不限长。
QString truncate(const QString &text, int limit,
                 const QString &suffix = QString(QChar(0x2026)));

/// 分页：每页至多 ``maxLines`` 行，**不丢内容**，长文拆成多页翻着看。末页只剩
/// 1–2 行时从前一页匀一行过来（3+1 → 2+2、3+2 → 2+3），免得末页像被截断。
/// 返回页列表（每页已含 `\n` 行分隔）；单元素 = 一页够用；空文本返回空表。
QStringList paginate(const QFontMetrics &metrics, const QString &text, int width, int maxLines,
                     bool keepBreaks = false);

/// 单页气泡（常驻 / 带按钮）：全文逐字换行，不限行数、不分页。
QStringList singlePage(const QFontMetrics &metrics, const QString &text, int width);

/// 一页的建议停留时长（按字数自适应，钳 2500–8000 ms）。
int pageDwellMs(const QString &page);

/// 多页气泡的逐页停留表：末页额外加「回首页」停顿；单页时与逐页自适应口径一致。
QList<int> pageDwellsMs(const QStringList &pages);

/// 页码圆点：当前页实心 ●、其余空心 ○；单页返回空串。
QString pageDots(int index, int total);

}  // namespace pet::bubbletext
