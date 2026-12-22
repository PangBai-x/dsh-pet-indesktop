#pragma once

#include <QIcon>
#include <QPixmap>
#include <QPoint>
#include <QWidget>

class QMouseEvent;
class QPaintEvent;

namespace pet {

/// 桌宠主窗（M0 底座）：
/// 无边框 / 透明背景 / 置顶 / 不进任务栏 / 不抢前台焦点；左键拖动、右键菜单、
/// 位置记忆。M0 先以图标占位显示（后续里程碑接入 webm 动画播放）。
class PetWindow : public QWidget {
    Q_OBJECT

public:
    explicit PetWindow(QString assetsDir, QWidget *parent = nullptr);

    /// 恢复窗口位置：合法（落在某个屏幕可见区域内）就照记录恢复，否则回默认右下角。
    void restorePosition(const QPoint &saved);
    /// 回到主屏右下角（保留边距）。
    void resetToDefaultCorner();
    /// 托盘/窗口图标（assets/icon.ico；缺失时走回退图标）。
    QIcon trayIcon() const;
    QPoint suggestedPosition() const { return m_suggestedPos; }
    QString assetsDir() const { return m_assetsDir; }

signals:
    /// 拖动结束（或「回到右下角」）后位置有变，由控制器落盘。
    void positionCommitted(QPoint pos);
    void hideRequested();
    void quitRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    QPoint defaultCornerPos() const;
    bool isOnSomeScreen(const QPoint &topLeft) const;
    void showContextMenu(const QPoint &globalPos);

    QString m_assetsDir;
    QPixmap m_icon;
    QPoint m_suggestedPos{-1, -1};
    bool m_dragging = false;
    bool m_dragMoved = false;
    QPoint m_dragOffset;
};

}  // namespace pet
