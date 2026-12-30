#include "processdetails.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <sys/resource.h>

static QByteArray readProc(int pid, const char* file) {
    QFile f(QString("/proc/%1/%2").arg(pid).arg(file));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

static QString statusField(const QByteArray& status, const QByteArray& key) {
    for (const auto& line : status.split('\n'))
        if (line.startsWith(key + ':'))
            return QString::fromUtf8(line.mid(key.size() + 1).trimmed());
    return {};
}

ProcessDetails readProcessDetails(int pid) {
    ProcessDetails d;
    const QByteArray status = readProc(pid, "status");
    d.name       = statusField(status, "Name");
    d.state      = statusField(status, "State");
    d.ppid       = statusField(status, "PPid");
    d.threads    = statusField(status, "Threads");
    d.memory     = statusField(status, "VmRSS");
    d.peakMemory = statusField(status, "VmHWM");
    d.nice       = ::getpriority(PRIO_PROCESS, pid);

    // other users' processes hide these unless we run as root
    const QDir fds(QString("/proc/%1/fd").arg(pid));
    if (fds.isReadable())
        d.openFiles = fds.entryList(QDir::NoDotAndDotDot | QDir::System | QDir::Files | QDir::Dirs).size();
    d.executable = QFileInfo(QString("/proc/%1/exe").arg(pid)).symLinkTarget();
    d.directory  = QFileInfo(QString("/proc/%1/cwd").arg(pid)).symLinkTarget();

    QByteArray cmd = readProc(pid, "cmdline");
    cmd.replace('\0', ' ');
    d.command = QString::fromUtf8(cmd).trimmed();
    return d;
}
