#pragma once

#include <QFrame>
#include <QPoint>
#include <QRect>
#include <QString>

#include "ui/UiTheme.h"

class QComboBox;
class QLabel;
class QKeyEvent;
class QMouseEvent;
class QPlainTextEdit;
class QPushButton;

namespace pet {

/// 截图翻译结果面板（M4-T20，移植自旧版 `pet/screen_capture/result_panel.py` 的
/// 翻译展示面）：无边框圆角卡片浮窗——标题「截图翻译」+ 状态行（已翻译 · N 字）
/// + 复制原文 / 复制译文 / 关闭；「原文」槽 + 分隔线 + 「译文」槽；底部「译为」
/// 语言行（自动检测 / 中文 / English / 日本語，切换即用缓存原文重翻，不重跑 OCR）。
///
/// 位置：`showBelow(anchorGlobal)` 摆到选区正下方（贴屏幕边时夹回可用区域）；
/// 头部可拖动。面板是复用件：新一轮翻译复位语言行到「自动检测」（旧版同口径）。
class TranslatePanel : public QFrame {
    Q_OBJECT

public:
    explicit TranslatePanel(const uitheme::Theme &theme, QWidget *parent = nullptr);

    /// 加载态：原文已就位，译文还在路上（显示「正在翻译…」，收起复制/语言行）。
    void showLoading(const QString &primary);
    /// 终态：原文 + 译文 + 状态行 + 是否显示语言行。
    void showResult(const QString &primary, const QString &secondary,
                    const QString &status, bool languageSelector);
    /// 无译文终态（未配服务 / 没识别到字 / 失败）：原文 + 状态行。
    void showStatus(const QString &primary, const QString &status,
                    bool languageSelector = false);

    /// 摆到锚点矩形（全局坐标）正下方；夹回屏幕可用区域。宽高随内容定。
    void showBelow(const QRect &anchorGlobal);

    QString statusText() const;
    QString primaryText() const;
    QString secondaryText() const;
    bool languageRowVisible() const;
    QComboBox *languageCombo() const { return m_language; }

signals:
    /// 语言行切换：target = auto / 中文 / English / 日本語。
    void languageChanged(const QString &target);
    /// 结果面板「继续提问…」：带着这张选区图转去截图问答浮窗（M4-T54）。
    void askRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void resetLanguageToAuto();
    void fitPanel();

    QLabel *m_title = nullptr;
    QLabel *m_status = nullptr;
    QPushButton *m_copyPrimary = nullptr;
    QPushButton *m_copySecondary = nullptr;
    QPushButton *m_close = nullptr;
    QLabel *m_primaryLabel = nullptr;
    QPlainTextEdit *m_primaryView = nullptr;
    QFrame *m_divider = nullptr;
    QLabel *m_secondaryLabel = nullptr;
    QPlainTextEdit *m_secondaryView = nullptr;
    QWidget *m_languageRow = nullptr;
    QComboBox *m_language = nullptr;
    QPushButton *m_askMore = nullptr;
    bool m_dragging = false;
    QPoint m_dragOffset;
};

}  // namespace pet
