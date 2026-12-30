#pragma once

#include <QObject>
#include <QPointer>
#include <QVector>
#include "toastwidget.h"

// toasts are children of the main window: top level windows get tiled by
// tiling window managers
class ToastManager : public QObject {
    Q_OBJECT
public:
    static ToastManager& instance();

    void setParentWidget(QWidget* parent);
    void raiseAll(); // after the window content was replaced

    void show(const QString& message, ToastType type = ToastType::Info);
    void info(const QString& msg)    { show(msg, ToastType::Info);    }
    void success(const QString& msg) { show(msg, ToastType::Success); }
    void warning(const QString& msg) { show(msg, ToastType::Warning); }
    void error(const QString& msg)   { show(msg, ToastType::Error);   }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    explicit ToastManager(QObject* parent = nullptr);
    void repositionAll();
    QPoint slotPos(const QWidget* toast, int index) const;

    QPointer<QWidget> m_parent;
    QVector<QPointer<ToastWidget>> m_toasts;
    static constexpr int MARGIN  = 16;
    static constexpr int SPACING = 8;
};
