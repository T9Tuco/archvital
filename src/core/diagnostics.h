#pragma once

#include <QStringList>
#include "datastructs.h"

namespace Diagnostics {

struct Command {
    QString     program;
    QStringList args;
};

Command systemdCommand();
Command journalCommand();

// ok = the command ran and exited 0, out = its stdout
DiagnosticFinding systemdFinding(bool ok, const QString& out);
DiagnosticFinding journalFinding(bool ok, const QString& out);

// everything that needs no external tool
QVector<DiagnosticFinding> localFindings(const CpuData& cpu,
                                         const QVector<DiskPartitionData>& parts,
                                         const QVector<ProcessData>& procs);

// blocking run of all checks, same order as the gui. for the cli
QVector<DiagnosticFinding> run(const CpuData& cpu,
                               const QVector<DiskPartitionData>& parts,
                               const QVector<ProcessData>& procs);

} // namespace Diagnostics
