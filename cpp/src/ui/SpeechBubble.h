#pragma once

#include <QElapsedTimer>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QTimer>
#include <QWidget>

namespace pet {

/// 头顶气泡（M1：点击自说自话；M3 语音朗读期间暂停自动隐藏沿同一套接口）。
///
/// 自动隐藏倒计时支持暂停/恢复（4.4.83 结论在 C++ 版保留）：
/// ``holdAutoHide()`` 停表并记住剩余毫秒，``releaseAutoHide()`` 接着走完剩余
/// 时间；剩余 ≤0 时恢复即收起。新内容覆盖 / dismiss / 窗口隐藏都会清暂停态，
/// 旧暂停态不会作用到新气泡上。
class SpeechBubble : public QWidget {
    Q_OBJECT

public:
    explicit SpeechBubble(QWidget *parent = nullptr);

    /// 在 ``anchorBottomCenter``（全局坐标，气泡尾巴尖）上方显示文本并开始
    /// 自动隐藏倒计时；空文本等价于 dismiss。
    void showText(const QString &text, const QPoint &anchorBottomCenter, int durationMs);
    /// 仅移动锚点（桌宠拖动/换位时跟随），不重置已走的倒计时。
    void moveAnchor(const QPoint &anchorBottomCenter);
    void dismiss();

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

protected:
    void paintEvent(QPaintEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void layoutForText();

    QString m_text;
    QRect m_textRect;
    QTimer m_hideTimer;
    QElapsedTimer m_elapsed;
    int m_totalMs = 3200;
    int m_remainingMs = 0;
    bool m_held = false;
};

}  // namespace pet
