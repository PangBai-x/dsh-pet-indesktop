#include "ui/CropDialog.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "core/ChatBackground.h"

#include <optional>

namespace pet {

/// 裁切画布：contain 展示原图，选区外压暗，拖拽移动选区，滚轮缩放。
class CropCanvas : public QWidget {
public:
    CropCanvas(const QPixmap &pixmap, const QRectF &box, qreal viewAspect,
               QWidget *parent = nullptr)
        : QWidget(parent), m_pix(pixmap), m_box(box), m_viewAspect(viewAspect) {
        setMinimumSize(360, 480);
        setMouseTracking(false);
    }

    QRectF box() const { return m_box; }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.fillRect(rect(), QColor(24, 26, 32));
        const QRectF disp = dispRect();
        p.drawPixmap(disp, m_pix, QRectF(m_pix.rect()));
        const QRectF box = boxRect();
        QPainterPath overlay;
        overlay.addRect(QRectF(rect()));
        QPainterPath hole;
        hole.addRect(box);
        p.fillPath(overlay.subtracted(hole), QColor(0, 0, 0, 150));
        p.setPen(QPen(QColor(255, 255, 255, 235), 2));
        p.drawRect(box);
        p.setPen(QPen(QColor(255, 255, 255, 90), 1));
        for (qreal t : {1.0 / 3.0, 2.0 / 3.0}) {
            p.drawLine(QPointF(box.left() + box.width() * t, box.top()),
                       QPointF(box.left() + box.width() * t, box.bottom()));
            p.drawLine(QPointF(box.left(), box.top() + box.height() * t),
                       QPointF(box.right(), box.top() + box.height() * t));
        }
        p.end();
    }

    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton && boxRect().contains(event->position())) {
            m_dragStart = event->position();
            m_boxStart = m_box;
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override {
        if (!m_dragStart.has_value() || !m_boxStart.has_value())
            return;
        const QRectF disp = dispRect();
        if (disp.isEmpty())
            return;
        const qreal dx = (event->position().x() - m_dragStart->x()) / disp.width();
        const qreal dy = (event->position().y() - m_dragStart->y()) / disp.height();
        const QRectF start = *m_boxStart;
        m_box = chatbg::clampCropBox(start.x() + dx, start.y() + dy, start.width(),
                                     artRatio(), m_viewAspect);
        update();
    }

    void mouseReleaseEvent(QMouseEvent *event) override {
        m_dragStart.reset();
        m_boxStart.reset();
        QWidget::mouseReleaseEvent(event);
    }

    void wheelEvent(QWheelEvent *event) override {
        const qreal factor = event->angleDelta().y() < 0 ? 1.1 : 1.0 / 1.1;
        const qreal cx = m_box.x() + m_box.width() / 2.0;
        const qreal cy = m_box.y() + m_box.height() / 2.0;
        const qreal nw = m_box.width() * factor;
        const QRectF next = chatbg::clampCropBox(cx - nw / 2.0, 0.0, nw, artRatio(),
                                                 m_viewAspect);
        const qreal nx = qBound(0.0, cx - next.width() / 2.0, 1.0 - next.width());
        const qreal ny = qBound(0.0, cy - next.height() / 2.0, 1.0 - next.height());
        m_box = QRectF(nx, ny, next.width(), next.height());
        update();
        event->accept();
    }

private:
    qreal artRatio() const {
        return m_pix.height() > 0 ? qreal(m_pix.width()) / m_pix.height() : 1.0;
    }
    QRectF dispRect() const {
        const qreal aw = m_pix.width();
        const qreal ah = m_pix.height();
        if (aw <= 0 || ah <= 0)
            return QRectF();
        const qreal scale = qMin(width() / aw, height() / ah);
        const qreal w = aw * scale;
        const qreal h = ah * scale;
        return QRectF((width() - w) / 2.0, (height() - h) / 2.0, w, h);
    }
    QRectF boxRect() const {
        const QRectF d = dispRect();
        return QRectF(d.left() + m_box.x() * d.width(), d.top() + m_box.y() * d.height(),
                      m_box.width() * d.width(), m_box.height() * d.height());
    }

    QPixmap m_pix;
    QRectF m_box;
    qreal m_viewAspect = chatbg::kDefaultViewAspect;
    std::optional<QPointF> m_dragStart;
    std::optional<QRectF> m_boxStart;
};

CropDialog::CropDialog(const QPixmap &pixmap, const QRectF &initialBox, qreal viewAspect,
                       QWidget *parent)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("裁切聊天背景"));
    const qreal aspect = viewAspect > 0.0 ? viewAspect : chatbg::kDefaultViewAspect;
    const qreal artRatio =
        pixmap.height() > 0 ? qreal(pixmap.width()) / pixmap.height() : 1.0;
    QRectF box = chatbg::clampCropBox(initialBox.x(), initialBox.y(), initialBox.width(),
                                      artRatio, aspect);
    if (box.isEmpty())
        box = chatbg::defaultCropBox(artRatio, aspect);
    m_canvas = new CropCanvas(pixmap, box, aspect, this);

    auto *hint = new QLabel(
        QStringLiteral("拖拽移动选区，滚轮缩放；保存后重新打开聊天窗生效"), this);
    hint->setStyleSheet(QStringLiteral("color:#8a8175; font-size:11px;"));
    hint->setWordWrap(true);
    auto *reset = new QPushButton(QStringLiteral("重置为主题默认"), this);
    auto *cancel = new QPushButton(QStringLiteral("取消"), this);
    auto *save = new QPushButton(QStringLiteral("保存选区"), this);
    save->setDefault(true);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(save, &QPushButton::clicked, this, &QDialog::accept);
    connect(reset, &QPushButton::clicked, this, [this]() {
        m_resetRequested = true;
        accept();
    });
    auto *row = new QHBoxLayout();
    row->addWidget(reset);
    row->addStretch(1);
    row->addWidget(cancel);
    row->addWidget(save);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_canvas, 1);
    layout->addWidget(hint);
    layout->addLayout(row);
}

QRectF CropDialog::cropBox() const {
    return m_canvas != nullptr ? m_canvas->box() : QRectF();
}

}  // namespace pet
