#pragma once

#include <QWidget>

class QLabel;
class QPushButton;

namespace pet {

/// 「厉害了我的鲸」趣图弹窗（M4-T10-3，移植自旧 Python `pet/fun_image_popup.py`）。
///
/// frameless 置顶半透明白卡片（圆角 16）：居中趣图 + 关闭 / 全部关闭按钮，
/// 卡片可拖拽；新窗按级联偏移 24px 堆叠（旧窗自动唤回前台）。
class FunImageWindow : public QWidget {
    Q_OBJECT

public:
    /// imagePath 图片不存在/不可读时构造出空窗（isValid() false，调用方不 show）。
    FunImageWindow(const QString &imagePath, const QString &title,
                   QWidget *parent = nullptr);

    bool isValid() const { return m_valid; }

signals:
    /// 关闭请求（管理器据此从列表摘除）；「全部关闭」由管理器统一处理。
    void closeRequested(FunImageWindow *self);
    void closeAllRequested();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    bool m_valid = false;
    bool m_dragging = false;
    QPoint m_dragStart;
    QPoint m_windowStart;
    QLabel *m_image = nullptr;
    QPushButton *m_closeButton = nullptr;
    QPushButton *m_closeAllButton = nullptr;
};

/// 趣图窗管理器：持有存活窗列表、级联堆叠、全部关闭。
class FunImageWindows : public QObject {
    Q_OBJECT

public:
    explicit FunImageWindows(QObject *parent = nullptr);

    /// 从 imageDir（默认 assets/big_blue_fat_fish）随机选一张开新窗；
    /// 打开前唤回全部旧窗前台。无可用图片返回 false（显式失败不静默）。
    bool open(const QString &imageDir, const QString &title);

    /// 唤回全部窗前台（旧版 restore_ojingjing_windows 口径）。
    void restoreAll();

    /// 关闭全部窗。
    void closeAll();

    bool empty() const { return m_windows.isEmpty(); }

private:
    void forget(FunImageWindow *window);

    QList<FunImageWindow *> m_windows;
};

}  // namespace pet
