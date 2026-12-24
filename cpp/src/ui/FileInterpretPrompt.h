#pragma once

#include <QPoint>
#include <QString>
#include <QWidget>

class QHideEvent;
class QLabel;
class QPushButton;

namespace pet {

/// 文件解读询问气泡（M4-T43，旧版 `file_interpret` 的 `show_alert` 口径）：
/// 桌宠吃掉文件后常驻显示「要解读刚吃掉的 X 吗？」+「解读 / 不用了」按钮，
/// 不自动隐藏、不抢焦点；按钮点在气泡上完成（旧版 confirm/decline 回调语义）。
class FileInterpretPrompt : public QWidget {
    Q_OBJECT

public:
    explicit FileInterpretPrompt(QWidget *parent = nullptr);

    /// 在 ``anchorBottomCenter``（桌面坐标，气泡尾巴尖）上方显示询问；空 text 等价 dismiss。
    void showPrompt(const QString &text, const QString &subtitle,
                    const QPoint &anchorBottomCenter);
    void dismiss();
    bool isPending() const { return m_pending; }

signals:
    void confirmed();
    void declined();

protected:
    void paintEvent(QPaintEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void moveAnchor(const QPoint &anchorBottomCenter);

    QLabel *m_title = nullptr;
    QLabel *m_subtitle = nullptr;
    QPushButton *m_confirm = nullptr;
    QPushButton *m_decline = nullptr;
    QPoint m_anchor;
    bool m_pending = false;
};

}  // namespace pet
