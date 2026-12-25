#pragma once

#include <QFrame>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QString>

#include "ui/UiTheme.h"

class QComboBox;
class QHideEvent;
class QKeyEvent;
class QLabel;
class QMouseEvent;
class QPlainTextEdit;
class QPushButton;
class QResizeEvent;
class QShowEvent;
class QSizeGrip;
class QWidget;

namespace pet {

class LoadingFish;

/// 截图结果浮层（M4-T20 翻译，M4-T78 起统一承载旧版 `result_panel.py`
/// 的「截图提取文字」）：无边框圆角卡片浮窗——标题 + 状态行 + 复制按钮 / 关闭；
/// 翻译态额外有「原文 / 译文」双槽与「译为」语言行，OCR 态单槽 + 「复制全文」。
///
/// 位置：`showBelow(anchorGlobal)` 摆到选区正下方（贴屏幕边时夹回可用区域）；
/// 头部可拖动、右下角 `QSizeGrip` 可缩放，用户拉过的尺寸在本实例内记住；
/// 不抢焦点、`WA_ShowWithoutActivating`，显示期间全局 Esc 可关闭（旧版同口径）。
///
/// 过程态：`startLoading(roundKey)` / `showOcrLoading(roundKey)` 展示品牌图标
/// 浮动喷泡泡动画（M4-T79，对齐旧版 `_LoadingFish`）；一轮操作一个 roundKey，
/// 同轮过程更新不重抽图标，终态或 `endLoading(roundKey)` 收口停表。
class TranslatePanel : public QFrame {
    Q_OBJECT

public:
    explicit TranslatePanel(const uitheme::Theme &theme, const QString &assetsDir = QString(),
                            QWidget *parent = nullptr);

    /// 过程态：品牌图标浮动 + 喷泡泡动画（素材缺席回退三点跳动）；隐藏复制/语言/状态行。
    void startLoading(int roundKey);
    /// OCR 过程态：标题「截图提取文字」+ 加载动画，等本地识别完成后切 showOcrResult。
    void showOcrLoading(int roundKey);
    /// 失败/取消时显式收口自己那一轮的加载动画（键不合不动别人的轮）。
    void endLoading(int roundKey);
    bool isLoading() const;
    /// OCR 终态：标题「截图提取文字」+ 识别正文 + 状态行 + 「复制全文」/「继续提问…」。
    void showOcrResult(const QString &text, const QString &status);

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
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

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
    QSizeGrip *m_grip = nullptr;
    LoadingFish *m_loading = nullptr;
    QString m_assetsDir;
    int m_roundKey = 0;
    QSize m_userSize;       ///< 用户用 grip 拉过的尺寸（进程内记忆，不碰配置）
    QString m_copyNormalText;  ///< 「复制」按钮的常态文案（「复制」/「复制原文」/「复制全文」）
    bool m_applyingSize = false;
    bool m_dragging = false;
    QPoint m_dragOffset;
};

}  // namespace pet
