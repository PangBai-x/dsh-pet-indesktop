#pragma once

#include <QWidget>

class QLabel;
class QTimer;

namespace pet {

/// 桌面右下角自绘通知（M4-T10-2，移植自旧 Python `pet/desktop_notify.py`）。
///
/// QSystemTrayIcon::showMessage 在托盘图标被收进「隐藏的图标」时可能不弹窗；
/// 这里提供轻量置顶自绘气泡（frameless + 置顶 + 不抢焦点 + 半透明深色圆角），
/// 确保切走窗口也能在右下角看到通知，点击可触发回调。
class NotificationPopup : public QWidget {
    Q_OBJECT

public:
    /// durationMs 最短 1500ms（与旧版同口径），默认 5000ms。
    NotificationPopup(const QString &title, const QString &message,
                      int durationMs = 5000, QWidget *parent = nullptr);

    /// 右下角定位（stackIndex>0 时向上堆叠，防止把第一屏顶出屏幕）。
    void positionBottomRight(int stackIndex = 0);

    bool isClosed() const { return m_closed; }

signals:
    /// 左键点击；回调触发后自动关闭。
    void clicked();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    void resizeForText();

    QString m_title;
    QString m_message;
    bool m_closed = false;
    QTimer *m_closeTimer = nullptr;
};

}  // namespace pet
