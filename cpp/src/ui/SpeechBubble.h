#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QPixmap>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QTimer>
#include <QWidget>

#include "core/BubbleStyle.h"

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
class SpeechBubble : public QWidget {
    Q_OBJECT

public:
    explicit SpeechBubble(QWidget *parent = nullptr);

    /// 在 ``anchorBottomCenter``（全局坐标，气泡尾巴尖）上方显示文本并开始
    /// 自动隐藏倒计时；空文本等价于 dismiss。
    void showText(const QString &text, const QPoint &anchorBottomCenter, int durationMs);
    /// 配图气泡（M4-T11R）：按 ``scalePercent``（50-300，100 = 默认基准宽）
    /// 等比缩放 ``image`` 显示；空图等价 dismiss。
    void showImage(const QPixmap &image, const QPoint &anchorBottomCenter, int durationMs,
                   int scalePercent = 100);
    /// 气泡按钮（旧版提醒队列 buttons，如「知道了」）；空列表移除按钮。
    void setButtons(const QStringList &labels);
    /// 仅移动锚点（桌宠拖动/换位时跟随），不重置已走的倒计时。
    void moveAnchor(const QPoint &anchorBottomCenter);
    void dismiss();

    /// 气泡文字缩放（M4-T24，旧版键 bubble_text_scale）：百分比 50–300，100 = 默认。
    /// 字号与换行宽度同一系数等比放大；对正在显示的文字气泡立即重排并保持锚点。
    void setTextScalePercent(int percent);
    int textScalePercent() const { return m_textScalePercent; }

    /// 气泡方案预设（M4-T56，旧版 `self_talk_bubble_style` 五套）。
    void setStyleId(const QString &id);
    QString styleId() const { return m_preset.id; }
    /// 桌宠窗口全局矩形（定位算法据此避开桌宠、决定尾巴指向）。
    void setAnchorRect(const QRect &globalRect) { m_anchorRect = globalRect; }

    QString text() const { return m_text; }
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
    void layoutForText();
    void layoutForImage();

    QString m_text;
    bubblestyle::Preset m_preset = bubblestyle::preset(QStringLiteral("classic_top"));
    QRect m_anchorRect;
    int m_tailX = 0;
    QRect m_textRect;
    QPoint m_anchor;           ///< 最近一次的尾巴尖全局坐标（缩放重排后复位用）
    int m_textScalePercent = 100;
    QPixmap m_image;      ///< 非空 = 配图气泡
    QRect m_imageRect;
    QStringList m_buttonLabels;
    QList<QRect> m_buttonRects;
    int m_imageScale = 100;
    QTimer m_hideTimer;
    QElapsedTimer m_elapsed;
    int m_totalMs = 3200;
    int m_remainingMs = 0;
    bool m_held = false;
};

}  // namespace pet
