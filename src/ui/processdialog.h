#pragma once

#include <QDialog>
#include <QHash>

class QLabel;
class QMenu;
class QPushButton;

// the one way the ui touches a process: confirmed, checked against its start
// ticks so a recycled PID is never hit, and reported with a toast
namespace ProcessActions {
void send(QWidget* parent, int pid, const QByteArray& ticks, const QString& name, int sig);
void endTree(QWidget* parent, int pid, const QByteArray& ticks, const QString& name);
void renice(int pid, const QByteArray& ticks, const QString& name, int value);
void addSignals(QMenu* menu, QWidget* parent, int pid, const QByteArray& ticks, const QString& name);
void addPriorities(QMenu* menu, QWidget* parent, int pid, const QByteArray& ticks, const QString& name);
void addToMenu(QMenu* menu, QWidget* parent, int pid, const QByteArray& ticks, const QString& name);
}

// live details for one process, opened by double clicking it in the task list
class ProcessDialog : public QDialog {
    Q_OBJECT
public:
    ProcessDialog(int pid, QWidget* parent = nullptr, const QByteArray& startTicks = {});

private:
    void refresh();

    int        m_pid;
    QByteArray m_startTicks;
    QHash<QString, QLabel*> m_values;
    QVector<QPushButton*> m_actions;
};
