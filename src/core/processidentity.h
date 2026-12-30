#pragma once

#include <QByteArray>
#include <QFile>
#include <QString>
#include <cerrno>
#include <signal.h>
#include <sys/syscall.h>
#include <unistd.h>

// Linux recycles PIDs. A process is only "the same one" if its start time matches.
inline QByteArray processStartTicks(int pid) {
    QFile f(QString("/proc/%1/stat").arg(pid));
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QByteArray stat = f.readAll();
    // the command name may contain spaces, so count fields after the last ')'
    const auto fields = stat.mid(stat.lastIndexOf(')') + 2).split(' ');
    return fields.size() > 19 ? fields[19] : QByteArray();
}

// signals the process only if it is still the one the user picked
inline bool signalProcess(int pid, const QByteArray& startTicks, int sig) {
    const int fd = static_cast<int>(::syscall(SYS_pidfd_open, pid, 0));
    if (fd < 0) return false;
    bool ok = false;
    if (startTicks.isEmpty() || processStartTicks(pid) != startTicks)
        errno = ESRCH;
    else
        ok = ::syscall(SYS_pidfd_send_signal, fd, sig, nullptr, 0) == 0;
    const int saved = errno;
    ::close(fd);
    errno = saved;
    return ok;
}
