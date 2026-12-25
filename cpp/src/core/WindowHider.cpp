#include "core/WindowHider.h"

#include <QApplication>

namespace pet {

QList<QWidget *> visibleTopLevelWindows() {
    QList<QWidget *> windows;
    if (QApplication::instance() == nullptr)
        return windows;
    const QWidgetList topLevels = QApplication::topLevelWidgets();
    for (QWidget *widget : topLevels) {
        if (widget != nullptr && widget->isWindow() && widget->isVisible())
            windows.append(widget);
    }
    return windows;
}

WindowHider::WindowHider(QList<QWidget *> candidates) {
    m_candidates.reserve(candidates.size());
    for (QWidget *widget : candidates)
        m_candidates.append(widget);
}

int WindowHider::hideAll() {
    if (!m_hidden.isEmpty())
        return 0;
    for (const QPointer<QWidget> &guard : m_candidates) {
        QWidget *window = guard.data();
        if (window == nullptr || !window->isVisible())
            continue;
        Entry entry;
        entry.window = window;
        entry.wasActive = window->isActiveWindow();
        window->hide();
        m_hidden.append(entry);
    }
    return m_hidden.size();
}

int WindowHider::restoreAll() {
    const QList<Entry> hidden = m_hidden;
    m_hidden.clear();
    int restored = 0;
    for (const Entry &entry : hidden) {
        QWidget *window = entry.window.data();
        if (window == nullptr)
            continue;  // 窗口在隐藏期间被销毁
        window->show();
        if (entry.wasActive)
            window->activateWindow();
        ++restored;
    }
    return restored;
}

}  // namespace pet
