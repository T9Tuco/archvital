#include "toastmanager.h"
#include <QEvent>
#include <algorithm>

ToastManager& ToastManager::instance() {
    static ToastManager inst;
    return inst;
}

ToastManager::ToastManager(QObject* parent) : QObject(parent) {}

void ToastManager::setParentWidget(QWidget* parent) {
    m_parent = parent;
    if (m_parent) m_parent->installEventFilter(this);
}

void ToastManager::show(const QString& message, ToastType type) {
    if (!m_parent) return;

    auto* toast = new ToastWidget(message, type, m_parent);
    // Fit text
    toast->adjustSize();
    int w = std::max(toast->width(), 260);
    toast->setFixedWidth(w);

    connect(toast, &ToastWidget::dismissed, this, [this, toast]{
        m_toasts.removeAll(toast);
        toast->hide();
        toast->deleteLater();
        repositionAll();
    });

    repositionAll();
    m_toasts.append(toast);
    toast->slideIn(slotPos(toast, m_toasts.size() - 1));
    raiseAll();
}

void ToastManager::raiseAll() {
    if (!m_parent) return;
    for (const auto& t : m_toasts)
        if (t) t->raise();
    // the boot screen keeps covering everything, toasts included
    if (auto* boot = m_parent->findChild<QWidget*>("bootScreen", Qt::FindDirectChildrenOnly))
        boot->raise();
}

bool ToastManager::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_parent && event->type() == QEvent::Resize) repositionAll();
    return false;
}

// stacked upwards from the bottom right corner
QPoint ToastManager::slotPos(const QWidget* toast, int index) const {
    return {m_parent->width() - toast->width() - MARGIN,
            m_parent->height() - toast->height() - MARGIN
                - index * (toast->height() + SPACING)};
}

void ToastManager::repositionAll() {
    m_toasts.removeAll(nullptr);
    if (!m_parent) return;
    for (int i = 0; i < m_toasts.size(); i++)
        m_toasts[i]->moveToSlot(slotPos(m_toasts[i], i));
}
