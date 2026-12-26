#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QPixmap>
#include <QPoint>
#include <QPointer>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QWidget>

#include "core/BubbleStyle.h"
#include "core/BubbleText.h"

class QMouseEvent;

namespace pet {

/// 头顶气泡（M1：点击自说自话；M3 语音朗读期间暂停自动隐藏沿同一套接口）。
///
/// 自动隐藏倒计时支持暂停/恢复（4.4.83 结论在 C++ 版保留）：
/// ``holdAutoHide()`` 停表并记住剩余毫秒，``releaseAutoHide()`` 接着走完剩余
/// 时间；剩余 ≤0 时恢复即收起。新内容覆盖 / dismiss / 窗口隐藏都会清暂停态，
/// 旧暂停态不会作用到新气泡上。
///
/// M4-T11R：补齐旧版「气泡配图」（``showImage``）——自言自语/点击回应掷骰
/// 出图（旧 pick_self_talk_choice 二选一口径：出图就不出文本）。
///
/// M4-T80：补齐旧版 `speech_bubble_text.py` 的长文本口径——文本先规整再**逐字**
/// 换行（避头尾），每页至多 `bubbletext::maxLines` 行（短文案 3 行、长文案 6 行），
/// 长文自动分页翻着看（底部圆点页码 ● ○ ○），**不丢内容也不撑成一根长条**；
/// 列宽随文案长度自适应放宽（240 → 360，随「气泡文字大小」等比缩放）。多页时
/// 总时长 = max(传入时长, 逐页停留之和)；末页停住等总倒计时收起。常驻（sticky）
/// 与带按钮的气泡强制单页（全文换行、不分页）。``text()`` 始终是原文（提醒队列
/// 按它对账），``displayText()`` 才是当前页画出来的字。
class SpeechBubble : public QWidget {
    Q_OBJECT

public:
    explicit SpeechBubble(QWidget *parent = nullptr);

    /// 在 ``anchorBottomCenter``（全局坐标，气泡尾巴尖）上方显示文本并开始
    /// 自动隐藏倒计时；空文本等价于 dismiss。``sticky=true``（常驻提醒）强制单页。
    /// ``subtitle``（M4-T94，旧版 `show_alert(subtitle=...)`）：正文下方的小字说明行，
    /// 空串不占位；同一正文可单独经 ``setSubtitle`` 更新。
    /// ``accent``（4.4.194，D67/D69 live 分源配色）：合法 #RRGGBB 时染徽标与气泡边框，
    /// 空串跟随预设样式。
    void showText(const QString &text, const QPoint &anchorBottomCenter, int durationMs,
                  bool sticky = false, const QString &subtitle = QString(),
                  const QString &accent = QString());
    /// 配图气泡（M4-T11R）：按 ``scalePercent``（50-300，100 = 默认基准宽）
    /// 等比缩放 ``image`` 显示；空图等价 dismiss。
    void showImage(const QPixmap &image, const QPoint &anchorBottomCenter, int durationMs,
                   int scalePercent = 100);
    /// 气泡副标题（正文下方小字行）；空串清除。已显示时立即重排并保持锚点。
    void setSubtitle(const QString &subtitle);
    QString subtitle() const { return m_subtitle; }
    /// 分源强调色（#RRGGBB，空串清除）；立即重绘徽标与边框。
    void setAccent(const QString &color);
    QString accent() const { return m_accent; }
    /// 气泡按钮（旧版提醒队列 buttons，如「知道了」）；空列表移除按钮。
    /// 带按钮 = 交互气泡，强制单页。
    void setButtons(const QStringList &labels);
    /// 仅移动锚点（桌宠拖动/换位时跟随），不重置已走的倒计时。
    void moveAnchor(const QPoint &anchorBottomCenter);
    void dismiss();
    /// 静默收起（M4-T94）：不发 ``hidden`` 信号——设置页抑制等「暂时让位」场景用，
    /// 上层据此保留提醒队列当前项，恢复后再泵回；超时/用户关闭仍走 ``dismiss``。
    void hideQuietly();

    /// 气泡文字缩放（M4-T24，旧版键 bubble_text_scale）：百分比 50–300，100 = 默认。
    /// 字号与换行宽度同一系数等比放大；对正在显示的文字气泡立即重排并保持锚点。
    void setTextScalePercent(int percent);
    int textScalePercent() const { return m_textScalePercent; }

    /// 气泡方案预设（M4-T56，旧版 `self_talk_bubble_style` 五套）。
    void setStyleId(const QString &id);
    QString styleId() const { return m_preset.id; }
    /// 桌宠窗口全局矩形（定位算法据此避开桌宠、决定尾巴指向）。
    void setAnchorRect(const QRect &globalRect) { m_anchorRect = globalRect; }

    /// 直播捕获兼容（M4-T85，旧版 `speech_bubble.set_capture_compat`，issue #62）：开启后
    /// 气泡不再是独立的置顶 Tool 窗口，改为 ``host`` 的子控件——直播姬 / OBS 捕获主窗时
    /// 连气泡一起拍到。可用区随之从整块屏幕收窄为主窗矩形（子控件越界会被主窗裁掉），
    /// 坐标落到主窗的局部系。关闭后恢复独立 Tool 窗口；两种形态之间保持「原本可见才可见」。
    void setCaptureCompat(bool on, QWidget *host = nullptr);
    bool captureCompat() const { return m_captureCompat; }

    /// 原文（规整前的完整文本）。
    QString text() const { return m_rawText; }
    /// 当前页实际画出来的字（含 `\n` 行分隔）。
    QString displayText() const { return m_displayText; }
    int pageCount() const { return m_pages.size(); }
    int pageIndex() const { return m_pageIndex; }
    /// 页码圆点（当前页实心 ●、其余空心 ○）；单页为空串。
    QString pageDotsText() const { return m_pageDots; }
    /// 固定每页停留时长（毫秒，≤0 恢复「按字数自适应」）。自动翻页的节奏不该
    /// 让单测去等 2.5–8 秒——测试用它把翻页压到几十毫秒。
    void setFixedPageDwellMs(int ms) { m_fixedPageDwellMs = ms; }

    bool isHoldingAutoHide() const { return m_held; }
    /// 不暂停时返回当前剩余倒计时（ms），暂停时返回被记住的剩余值。
    int remainingAutoHideMs() const;

    /// 暂停自动隐藏；返回 true 表示当前处于暂停态（重复调用幂等，不覆盖剩余）。
    bool holdAutoHide();
    /// 恢复自动隐藏并接着走完剩余时间；剩余 ≤0 时立即收起。未暂停返回 false。
    bool releaseAutoHide();

signals:
    /// 气泡因超时 / dismiss / 父窗口隐藏而隐藏（上层据此解除点击门禁）。
    void hidden();
    /// 普通气泡左键点击（M4-T25，旧版 _on_speech_bubble_clicked 口径）：常驻
    /// （holdAutoHide 暂停中）的交互/告警气泡不发——只有普通气泡可点开快捷对话。
    void clicked();
    /// 气泡按钮被点击（index 对应 setButtons 传入的序号）。
    void buttonClicked(int index);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void layoutForText(bool preservePaging);
    void layoutForImage();
    /// 按 ``m_pageDwellMs`` 启动当前页的翻页计时。
    void startPageTimer();
    void onPageTimeout();

    QString m_rawText;         ///< 原文
    QString m_displayText;     ///< 当前页的字（逐字换行后的行，`\n` 分隔）
    QStringList m_pages;       ///< 分页（≥1 项；常驻/带按钮恒 1 项）
    QList<int> m_pageDwellMs;  ///< 逐页停留（仅多页时非空）
    int m_pageIndex = 0;
    QString m_pageDots;        ///< 页码圆点（单页为空）
    int m_fixedPageDwellMs = 0;
    int m_column = 0;          ///< 本次实际使用的文本列宽
    bool m_stickyRequested = false;  ///< showText(..., sticky=true)
    bubblestyle::Preset m_preset = bubblestyle::preset(QStringLiteral("classic_top"));
    QRect m_anchorRect;
    int m_tailX = 0;
    QRect m_textRect;
    QRect m_subtitleRect;
    QString m_subtitle;        ///< 副标题（正文下方小字行，空串不占位）
    QString m_accent;          ///< 分源强调色（#RRGGBB；空 = 跟随预设）
    QRect m_dotsRect;
    QPoint m_anchor;           ///< 最近一次的尾巴尖全局坐标（缩放重排后复位用）
    bool m_captureCompat = false;     ///< 直播捕获兼容：是主窗的子控件而不是独立窗口
    QPointer<QWidget> m_captureHost;  ///< 子控件形态下的宿主（主窗；销毁后自动置空）
    int m_textScalePercent = 100;
    QPixmap m_image;      ///< 非空 = 配图气泡
    QRect m_imageRect;
    QStringList m_buttonLabels;
    QList<QRect> m_buttonRects;
    int m_imageScale = 100;
    QTimer m_hideTimer;
    QTimer m_pageTimer;
    QElapsedTimer m_elapsed;
    int m_baseMs = 3200;   ///< 调用方给的时长（多页时是总时长的下限）
    int m_totalMs = 3200;  ///< 实际倒计时（多页时 = max(入参, 逐页停留之和)）
    int m_remainingMs = 0;
    bool m_held = false;
    bool m_quietHide = false;  ///< hideQuietly() 期间抑制 hidden 信号
};

}  // namespace pet
