#include "processdialog.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QDir>
#include <QFile>
#include <cstring>
#include <sys/resource.h>
#include "core/processdetails.h"
#include "core/processidentity.h"
#include "ui/stylesheet.h"
#include "ui/toastmanager.h"

static QByteArray readProc(int pid, const char* file) {
    QFile f(QString("/proc/%1/%2").arg(pid).arg(file));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

namespace ProcessActions {

static const char* signalName(int sig) {
    switch (sig) {
        case SIGHUP:  return "SIGHUP";
        case SIGINT:  return "SIGINT";
        case SIGQUIT: return "SIGQUIT";
        case SIGKILL: return "SIGKILL";
        case SIGTERM: return "SIGTERM";
        case SIGUSR1: return "SIGUSR1";
        case SIGUSR2: return "SIGUSR2";
        case SIGSTOP: return "SIGSTOP";
        case SIGCONT: return "SIGCONT";
    }
    return "signal";
}

static QString describe(int pid, const QString& name) {
    return QString("%1 (PID %2)").arg(name).arg(pid);
}

static bool confirm(QWidget* parent, const QString& title, const QString& text) {
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::Yes | QMessageBox::No, parent);
    box.setTextFormat(Qt::PlainText); // process names are not markup
    box.setDefaultButton(QMessageBox::No);
    box.setEscapeButton(QMessageBox::No);
    return box.exec() == QMessageBox::Yes;
}

static void fail(const QString& what, int error) {
    ToastManager::instance().error(what + ": " + QString::fromLocal8Bit(std::strerror(error)));
}

void send(QWidget* parent, int pid, const QByteArray& ticks, const QString& name, int sig) {
    // stop and continue can be undone, everything else may end the process
    if (sig != SIGSTOP && sig != SIGCONT &&
        !confirm(parent, QString("Send %1?").arg(signalName(sig)),
                 QString("Send %1 to %2?").arg(signalName(sig), describe(pid, name))))
        return;
    if (signalProcess(pid, ticks, sig))
        ToastManager::instance().success(
            QString("Sent %1 to %2").arg(signalName(sig), describe(pid, name)));
    else
        fail("Failed to signal " + describe(pid, name), errno);
}

namespace {
struct Member {
    int        pid;
    QByteArray ticks;
};
}

// the process and all its descendants, parents before children
static QVector<Member> processTree(int root, const QByteArray& rootTicks) {
    QMultiHash<int, Member> children;
    const auto entries = QDir("/proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& entry : entries) {
        bool isPid = false;
        const int pid = entry.toInt(&isPid);
        if (!isPid) continue;
        const QByteArray stat = readProc(pid, "stat");
        const auto fields = stat.mid(stat.lastIndexOf(')') + 2).split(' ');
        if (fields.size() > 19) children.insert(fields[1].toInt(), {pid, fields[19]});
    }

    QVector<Member> tree{{root, rootTicks}};
    for (int i = 0; i < tree.size(); ++i) {
        const Member parent = tree[i];
        for (const Member& child : children.values(parent.pid))
            // a child cannot be older than its parent, that would be a recycled PID
            if (child.ticks.toLongLong() >= parent.ticks.toLongLong()) tree.append(child);
    }
    return tree;
}

void endTree(QWidget* parent, int pid, const QByteArray& ticks, const QString& name) {
    const int count = processStartTicks(pid) == ticks ? processTree(pid, ticks).size() : 0;
    if (count == 0) return fail("Failed to end " + describe(pid, name), ESRCH);
    if (!confirm(parent, "End process tree?",
                 QString("Send SIGTERM to %1 and its child processes (%2 in total)?")
                     .arg(describe(pid, name)).arg(count)))
        return;
    if (processStartTicks(pid) != ticks) return fail("Failed to end " + describe(pid, name), ESRCH);

    // scanned again, children may have come and gone while the question was open
    auto tree = processTree(pid, ticks);
    for (int i = 0; i < tree.size(); ++i)       // if we are part of it, go last
        if (tree[i].pid == ::getpid()) { tree.move(i, tree.size() - 1); break; }

    int sent = 0, failed = 0, error = 0;
    for (const Member& member : std::as_const(tree)) {
        if (signalProcess(member.pid, member.ticks, SIGTERM)) ++sent;
        else if (errno != ESRCH) { ++failed; error = errno; } // already gone is fine
    }
    if (failed)
        fail(QString("%1 of %2 processes could not be ended").arg(failed).arg(tree.size()), error);
    else
        ToastManager::instance().success(
            QString("Sent SIGTERM to %1 processes of %2").arg(sent).arg(describe(pid, name)));
}

void renice(int pid, const QByteArray& ticks, const QString& name, int value) {
    const QString what = "Failed to renice " + describe(pid, name);
    if (ticks.isEmpty() || processStartTicks(pid) != ticks) return fail(what, ESRCH);
    // Linux keeps a nice value per thread, so every thread gets it
    const auto threads = QDir(QString("/proc/%1/task").arg(pid))
                             .entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    int error = threads.isEmpty() ? ESRCH : 0;
    for (const QString& tid : threads)
        if (::setpriority(PRIO_PROCESS, tid.toUInt(), value) != 0 && errno != ESRCH) error = errno;
    if (error) fail(what, error);
    else ToastManager::instance().success(
        QString("Nice %1 for %2").arg(value).arg(describe(pid, name)));
}

void addSignals(QMenu* menu, QWidget* parent, int pid, const QByteArray& ticks, const QString& name) {
    for (int sig : {SIGHUP, SIGINT, SIGQUIT, SIGUSR1, SIGUSR2})
        QObject::connect(menu->addAction(signalName(sig)), &QAction::triggered, parent,
                         [=]{ send(parent, pid, ticks, name, sig); });
}

void addPriorities(QMenu* menu, QWidget* parent, int pid, const QByteArray& ticks, const QString& name) {
    for (int value : {-10, -5, 0, 5, 10, 19})
        QObject::connect(menu->addAction(QString("Nice %1").arg(value)), &QAction::triggered, parent,
                         [=]{ renice(pid, ticks, name, value); });
    QObject::connect(menu->addAction("Custom…"), &QAction::triggered, parent, [=]{
        bool ok = false;
        const int value = QInputDialog::getInt(parent, "Renice", "Nice value (-20 to 19)",
                                               ::getpriority(PRIO_PROCESS, pid), -20, 19, 1, &ok);
        if (ok) renice(pid, ticks, name, value);
    });
}

void addToMenu(QMenu* menu, QWidget* parent, int pid, const QByteArray& ticks, const QString& name) {
    const std::pair<const char*, int> common[] = {
        {"Terminate (SIGTERM)", SIGTERM}, {"Kill (SIGKILL)", SIGKILL},
        {"Suspend (SIGSTOP)", SIGSTOP},   {"Resume (SIGCONT)", SIGCONT}};
    for (const auto& [label, sig] : common)
        QObject::connect(menu->addAction(label), &QAction::triggered, parent,
                         [=, sig = sig]{ send(parent, pid, ticks, name, sig); });
    auto* tree = menu->addAction("End process tree");
    tree->setEnabled(pid > 2); // init and kthreadd would mean the whole system
    QObject::connect(tree, &QAction::triggered, parent, [=]{ endTree(parent, pid, ticks, name); });
    addSignals(menu->addMenu("Send signal"), parent, pid, ticks, name);
    addPriorities(menu->addMenu("Renice"), parent, pid, ticks, name);
}

} // namespace ProcessActions

ProcessDialog::ProcessDialog(int pid, QWidget* parent, const QByteArray& startTicks)
    : QDialog(parent), m_pid(pid),
      m_startTicks(startTicks.isEmpty() ? processStartTicks(pid) : startTicks) {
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

    const QString name = QString::fromUtf8(readProc(pid, "comm")).trimmed();
    auto* buttons = new QHBoxLayout;
    auto addButton = [&](const QString& label) {
        auto* button = new QPushButton(label, this);
        button->setAutoDefault(false); // Enter must not signal anything
        buttons->addWidget(button);
        m_actions.append(button);
        return button;
    };
    connect(addButton("Terminate"), &QPushButton::clicked, this,
            [=, this]{ ProcessActions::send(this, pid, m_startTicks, name, SIGTERM); });
    connect(addButton("Kill"), &QPushButton::clicked, this,
            [=, this]{ ProcessActions::send(this, pid, m_startTicks, name, SIGKILL); });
    auto* tree = addButton("End tree");
    connect(tree, &QPushButton::clicked, this,
            [=, this]{ ProcessActions::endTree(this, pid, m_startTicks, name); });

    auto* signalMenu = new QMenu(this);
    for (const auto& [label, sig] : {std::pair{"SIGSTOP", SIGSTOP}, std::pair{"SIGCONT", SIGCONT}})
        connect(signalMenu->addAction(label), &QAction::triggered, this,
                [=, this, sig = sig]{ ProcessActions::send(this, pid, m_startTicks, name, sig); });
    ProcessActions::addSignals(signalMenu, this, pid, m_startTicks, name);
    addButton("Signal")->setMenu(signalMenu);
    auto* niceMenu = new QMenu(this);
    ProcessActions::addPriorities(niceMenu, this, pid, m_startTicks, name);
    addButton("Renice")->setMenu(niceMenu);
    buttons->addStretch();
    form->addRow(buttons);

    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &ProcessDialog::refresh);
    timer->start(1000);
    tree->setEnabled(pid > 2);
    refresh();
}

void ProcessDialog::refresh() {
    // keep the last values on screen once the process is gone
    if (m_startTicks.isEmpty() || processStartTicks(m_pid) != m_startTicks) {
        m_values["State"]->setText("process has exited");
        for (auto* button : std::as_const(m_actions)) button->setEnabled(false);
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
