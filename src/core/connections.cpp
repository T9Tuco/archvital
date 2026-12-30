#include "connections.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QHostAddress>
#include <QtEndian>
#include <unistd.h>

namespace {
struct Owner {
    int     pid;
    QString name;
};

// socket inode -> process; only our own processes are readable without root
QHash<quint64, Owner> socketOwners() {
    QHash<quint64, Owner> owners;
    const auto pids = QDir("/proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& entry : pids) {
        bool isPid = false;
        const int pid = entry.toInt(&isPid);
        if (!isPid) continue;

        QString name;
        const QByteArray dir = "/proc/" + entry.toLatin1() + "/fd";
        const auto fds = QDir(dir).entryList(QDir::System | QDir::Files | QDir::NoDotAndDotDot);
        for (const QString& fd : fds) {
            char target[64];
            const ssize_t n = ::readlink((dir + '/' + fd.toLatin1()).constData(), target, sizeof(target) - 1);
            if (n <= 9 || qstrncmp(target, "socket:[", 8) != 0) continue;
            if (name.isEmpty()) {
                QFile comm("/proc/" + entry + "/comm");
                if (comm.open(QIODevice::ReadOnly)) name = QString::fromUtf8(comm.readAll().trimmed());
            }
            owners.insert(QByteArray(target + 8, n - 9).toULongLong(), {pid, name});
        }
    }
    return owners;
}

// "0100007F:1F90" -> "127.0.0.1:8080" (the kernel prints host-order words)
QString endpoint(const QByteArray& field) {
    const auto parts = field.split(':');
    if (parts.size() != 2) return {};
    const auto port = parts[1].toUInt(nullptr, 16);
    const QString portText = port ? QString::number(port) : "*";

    if (parts[0].size() == 8) {
        const quint32 v = qFromBigEndian<quint32>(qToLittleEndian<quint32>(parts[0].toUInt(nullptr, 16)));
        return QHostAddress(v).toString() + ':' + portText;
    }
    Q_IPV6ADDR addr{};
    for (int word = 0; word < 4; ++word)
        qToLittleEndian<quint32>(parts[0].mid(word * 8, 8).toUInt(nullptr, 16), &addr.c[word * 4]);
    return '[' + QHostAddress(addr).toString() + "]:" + portText;
}

QString tcpState(const QByteArray& hex) {
    static const char* names[] = {"", "ESTABLISHED", "SYN_SENT", "SYN_RECV", "FIN_WAIT1", "FIN_WAIT2",
                                  "TIME_WAIT", "CLOSE", "CLOSE_WAIT", "LAST_ACK", "LISTEN", "CLOSING"};
    const uint i = hex.toUInt(nullptr, 16);
    return i < std::size(names) ? names[i] : "?";
}
} // namespace

QVector<Connection> readConnections() {
    const auto owners = socketOwners();
    QVector<Connection> result;

    for (const char* proto : {"tcp", "tcp6", "udp", "udp6"}) {
        QFile f(QString("/proc/net/%1").arg(proto));
        if (!f.open(QIODevice::ReadOnly)) continue;
        const auto lines = f.readAll().split('\n');
        for (int i = 1; i < lines.size(); ++i) {
            const auto c = lines[i].simplified().split(' ');
            if (c.size() < 10) continue;
            const bool udp = proto[0] == 'u';

            Connection conn;
            conn.proto  = proto;
            conn.local  = endpoint(c[1]);
            conn.remote = endpoint(c[2]);
            conn.state  = !udp ? tcpState(c[3]) : c[3] == "01" ? "ESTABLISHED" : "UNCONN";
            const auto owner = owners.constFind(c[9].toULongLong());
            if (owner != owners.constEnd()) {
                conn.pid = owner->pid;
                conn.process = owner->name;
            }
            result.append(conn);
        }
    }
    return result;
}
