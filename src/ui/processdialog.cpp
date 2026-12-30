#include "processdialog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QTimer>
#include <sys/resource.h>
#include "core/processidentity.h"
#include "ui/stylesheet.h"

static QByteArray readProc(int pid, const char* file) {
    QFile f(QString("/proc/%1/%2").arg(pid).arg(file));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

static QString statusField(const QByteArray& status, const QByteArray& key) {
    for (const auto& line : status.split('\n'))
        if (line.startsWith(key + ':'))
            return QString::fromUtf8(line.mid(key.size() + 1).trimmed());
    return "—";
}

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

    const QByteArray status = readProc(m_pid, "status");
    m_values["Name"]->setText(statusField(status, "Name"));
    m_values["State"]->setText(statusField(status, "State"));
    m_values["Parent PID"]->setText(statusField(status, "PPid"));
    m_values["Threads"]->setText(statusField(status, "Threads"));
    m_values["Memory"]->setText(statusField(status, "VmRSS"));
    m_values["Peak memory"]->setText(statusField(status, "VmHWM"));
    m_values["Nice"]->setText(QString::number(::getpriority(PRIO_PROCESS, m_pid)));

    // other users' processes hide these unless we run as root
    const QDir fds(QString("/proc/%1/fd").arg(m_pid));
    m_values["Open files"]->setText(fds.isReadable()
        ? QString::number(fds.entryList(QDir::NoDotAndDotDot | QDir::System | QDir::Files | QDir::Dirs).size())
        : "no access");
    for (const auto& [label, link] : {std::pair{"Executable", "exe"}, std::pair{"Directory", "cwd"}}) {
        const QString target = QFileInfo(QString("/proc/%1/%2").arg(m_pid).arg(link)).symLinkTarget();
        m_values[label]->setText(target.isEmpty() ? "no access" : target);
    }

    QByteArray cmd = readProc(m_pid, "cmdline");
    cmd.replace('\0', ' ');
    const QString command = QString::fromUtf8(cmd).trimmed();
    m_values["Command"]->setText(command.size() > 600 ? command.left(600) + " …"
                                 : command.isEmpty() ? "—" : command);
}
