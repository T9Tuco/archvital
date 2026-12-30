#include "processdialog.h"

#include <QFormLayout>
#include <QLabel>
#include <QTimer>
#include "core/processdetails.h"
#include "core/processidentity.h"
#include "ui/stylesheet.h"

ProcessDialog::ProcessDialog(int pid, QWidget* parent)
    : QDialog(parent), m_pid(pid), m_startTicks(processStartTicks(pid)) {
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(QString("PID %1").arg(pid));
    setMinimumWidth(560);

    auto* form = new QFormLayout(this);
    form->setContentsMargins(20, 18, 20, 18);
    form->setHorizontalSpacing(18);
    form->setVerticalSpacing(8);

    for (const char* key : {"Name", "State", "Parent PID", "Threads", "Nice", "Memory",
                            "Peak memory", "Open files", "Executable", "Directory", "Command"}) {
        auto* name = new QLabel(key, this);
        name->setStyleSheet(QString("color:%1;").arg(Style::textSec()));
        auto* value = new QLabel(this);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        value->setTextFormat(Qt::PlainText);
        value->setWordWrap(true);
        form->addRow(name, value);
        m_values[key] = value;
    }

    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &ProcessDialog::refresh);
    timer->start(1000);
    refresh();
}

void ProcessDialog::refresh() {
    // keep the last values on screen once the process is gone
    if (m_startTicks.isEmpty() || processStartTicks(m_pid) != m_startTicks) {
        m_values["State"]->setText("process has exited");
        return;
    }

    const ProcessDetails d = readProcessDetails(m_pid);
    const auto orDash = [](const QString& v) { return v.isNull() ? QString("—") : v; };
    m_values["Name"]->setText(orDash(d.name));
    m_values["State"]->setText(orDash(d.state));
    m_values["Parent PID"]->setText(orDash(d.ppid));
    m_values["Threads"]->setText(orDash(d.threads));
    m_values["Memory"]->setText(orDash(d.memory));
    m_values["Peak memory"]->setText(orDash(d.peakMemory));
    m_values["Nice"]->setText(QString::number(d.nice));
    m_values["Open files"]->setText(d.openFiles >= 0 ? QString::number(d.openFiles) : "no access");
    m_values["Executable"]->setText(d.executable.isEmpty() ? "no access" : d.executable);
    m_values["Directory"]->setText(d.directory.isEmpty() ? "no access" : d.directory);
    m_values["Command"]->setText(d.command.size() > 600 ? d.command.left(600) + " …"
                                 : d.command.isEmpty() ? "—" : d.command);
}
