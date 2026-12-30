#pragma once

#include <QString>

// what /proc/<pid> says about one process. a null string means the field was not
// there, an empty link or a -1 means we are not allowed to read it
struct ProcessDetails {
    QString name;
    QString state;
    QString ppid;
    QString threads;
    QString memory;      // "1234 kB" as the kernel prints it
    QString peakMemory;
    int     nice{0};
    int     openFiles{-1};
    QString executable;
    QString directory;
    QString command;
};

ProcessDetails readProcessDetails(int pid);
