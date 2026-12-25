#include "ui/MenuCheckLayer.h"

#include <QAction>
#include <QMenu>
#include <QPainter>
#include <QPen>
#include <QTimer>

namespace pet::menucheck {

namespace {

constexpr const char *kInstalledProperty = "petMenuCheckLayerInstalled";

/// 一整块菜单大小的状态图层；右侧固定槽位画「已勾选」。
class MenuCheckLayer : public QWidget {
public:
    explicit MenuCheckLayer(QMenu *parent) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        hide();
    }

protected:
    void paintEvent(QPaintEvent * /*event*/) override {
        auto *menu = qobject_cast<QMenu *>(parentWidget());
        if (menu == nullptr)
            return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        for (QAction *action : menu->actions()) {
            if (!action->isCheckable() || !action->isChecked() || !action->isVisible())
                continue;
            const QRect rect = menu->actionGeometry(action);
            const QPointF center(width() - 21.0, rect.center().y());
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(QStringLiteral("#1677e8")));
            painter.drawEllipse(QRectF(center.x() - 6.5, center.y() - 6.5, 13.0, 13.0));
            painter.setBrush(Qt::NoBrush);
            painter.setPen(
                QPen(QColor(QStringLiteral("#ffffff")), 1.55, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(QPointF(center.x() - 3.7, center.y()),
                             QPointF(center.x() - 1.2, center.y() + 2.4));
            painter.drawLine(QPointF(center.x() - 1.2, center.y() + 2.4),
                             QPointF(center.x() + 3.8, center.y() - 2.8));
        }
    }
};

}  // namespace

void install(QMenu *menu) {
    if (menu == nullptr || menu->property(kInstalledProperty).toBool())
        return;
    menu->setProperty(kInstalledProperty, true);
    auto *layer = new MenuCheckLayer(menu);
    QObject::connect(menu, &QMenu::aboutToShow, menu, [menu, layer]() {
        QTimer::singleShot(0, menu, [menu, layer]() {
            layer->setGeometry(menu->rect());
            layer->show();
            layer->raise();
            layer->update();
        });
    });
    QObject::connect(menu, &QMenu::aboutToHide, layer, &QWidget::hide);
    for (QAction *action : menu->actions()) {
        if (action->isCheckable()) {
            QObject::connect(action, &QAction::toggled, layer,
                             [layer]() { layer->update(); });
        }
    }
}

void installRecursive(QMenu *root) {
    if (root == nullptr)
        return;
    install(root);
    for (QMenu *sub : root->findChildren<QMenu *>())
        install(sub);
}

}  // namespace pet::menucheck
