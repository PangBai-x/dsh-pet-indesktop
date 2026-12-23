#pragma once

#include <QColor>
#include <QFont>
#include <QPixmap>
#include <QSize>
#include <QString>
#include <QWidget>

namespace pet {

/// 右键菜单首行彩蛋入口（M4-T29，移植旧版 `pet/context_menus/fun_entry.py` 的
/// `OjingjingMenuEntry`）：27px 圆形头像 + 标题（105px 省略号）+ 右侧指针图标与
/// 「请点击」提示（54×20）；悬停圆角高亮。点击发 activated()，由 PetWindow 关菜单
/// 并打开趣图弹窗。
class OjingjingMenuEntry : public QWidget {
    Q_OBJECT

public:
    OjingjingMenuEntry(const QString &title, const QString &hint, const QString &avatarPath,
                       const QColor &foreground, const QColor &hover, const QFont &font,
                       QWidget *parent = nullptr);

    QSize sizeHint() const override { return QSize(224, 39); }
    QString titleText() const { return m_title; }
    QString hintText() const { return m_hint; }
    bool hasAvatar() const { return !m_avatar.isNull(); }

signals:
    void activated();

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QPixmap m_avatar;
    QString m_title;
    QString m_hint;
    QColor m_foreground;
    QColor m_hover;
    QFont m_entryFont;
    bool m_hovered = false;
};

}  // namespace pet
