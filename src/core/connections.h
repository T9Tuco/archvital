#pragma once

#include <QString>
#include <QVector>

struct Connection {
    QString proto;   // tcp, tcp6, udp, udp6
    QString local;
    QString remote;
    QString state;
    int     pid{-1}; // -1: owner not readable (other users need root)
    QString process;
};

// open TCP and UDP sockets and the processes that own them
QVector<Connection> readConnections();
