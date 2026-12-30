#pragma once

#include <QDialog>
#include <QHash>

class QLabel;

// live details for one process, opened by double clicking it in the task list
class ProcessDialog : public QDialog {
    Q_OBJECT
public:
    ProcessDialog(int pid, QWidget* parent = nullptr);

private:
    void refresh();

    int        m_pid;
    QByteArray m_startTicks;
    QHash<QString, QLabel*> m_values;
};
