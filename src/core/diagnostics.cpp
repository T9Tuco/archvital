#include "diagnostics.h"

#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QTextStream>

namespace {
constexpr int JOURNAL_CAP = 20;
using Severity = DiagnosticFinding::Severity;

bool runBlocking(const Diagnostics::Command& command, QString& out) {
    QProcess p;
    p.start(command.program, command.args);
    if (!p.waitForFinished(10000)) return false;
    out = QString::fromLocal8Bit(p.readAllStandardOutput());
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}
} // namespace

namespace Diagnostics {

Command systemdCommand() {
    return {"systemctl", {"--failed", "--no-legend", "--plain", "--no-pager"}};
}

Command journalCommand() {
    return {"journalctl", {"-p", "2", "-b", "-q", "--no-pager", "-n", QString::number(JOURNAL_CAP)}};
}

DiagnosticFinding systemdFinding(bool ok, const QString& out) {
    if (!ok) return {Severity::Info, "Systemd: check unavailable", {}};
    const QString units = out.trimmed();
    if (units.isEmpty()) return {Severity::OK, "Systemd: All units healthy", {}};
    return {Severity::Error, "Failed Systemd Units", units.left(400)};
}

DiagnosticFinding journalFinding(bool ok, const QString& out) {
    if (!ok) return {Severity::Info, "Journal: check unavailable", {}};
    const QStringList lines = out.trimmed().split('\n', Qt::SkipEmptyParts);
    if (lines.isEmpty()) return {Severity::OK, "Journal: No critical errors since boot", {}};
    const QString count = lines.size() >= JOURNAL_CAP ? QString("%1+").arg(JOURNAL_CAP)
                                                      : QString::number(lines.size());
    return {Severity::Warning, count + " critical journal error(s) since boot",
            lines.mid(0, 5).join('\n')};
}

QVector<DiagnosticFinding> localFindings(const CpuData& cpu,
                                         const QVector<DiskPartitionData>& parts,
                                         const QVector<ProcessData>& procs) {
    QVector<DiagnosticFinding> findings;

    // cpu temperature
    if (cpu.packageTemp > 0) {
        if (cpu.packageTemp >= 95) {
            findings.append({Severity::Error,
                QString("CPU temp critical: %1°C").arg(cpu.packageTemp, 0,'f',1),
                "Consider improving cooling immediately."});
        } else if (cpu.packageTemp >= 80) {
            findings.append({Severity::Warning,
                QString("CPU temp high: %1°C").arg(cpu.packageTemp, 0,'f',1),
                "System is running hot — check thermal paste and airflow."});
        } else {
            findings.append({Severity::OK,
                QString("CPU temp normal: %1°C").arg(cpu.packageTemp, 0,'f',1), {}});
        }
    }

    // disk usage
    bool diskOk = true;
    for (const auto& part : parts) {
        if (part.usagePercent >= 85) {
            findings.append({Severity::Warning,
                QString("Disk usage high: %1 (%2%)")
                    .arg(part.mountPoint).arg(part.usagePercent, 0,'f',1),
                QString("Used: %1 / %2")
                    .arg(part.usedBytes / 1024/1024/1024)
                    .arg(part.totalBytes / 1024/1024/1024) + " GB"});
            diskOk = false;
        }
    }
    if (diskOk && !parts.isEmpty())
        findings.append({Severity::OK, "Disk usage: All filesystems OK", {}});

    // zombies
    QStringList zombies;
    for (const auto& p : procs)
        if (p.status == "Z")
            zombies.append(QString("%1 [%2]").arg(p.name).arg(p.pid));
    if (!zombies.isEmpty()) {
        findings.append({Severity::Warning,
            QString("%1 zombie process(es) detected").arg(zombies.size()),
            zombies.join(", ")});
    } else {
        findings.append({Severity::OK, "No zombie processes", {}});
    }

    // long uptime
    double uptimeSec = 0.0;
    QFile upf("/proc/uptime");
    if (upf.open(QIODevice::ReadOnly | QIODevice::Text))
        uptimeSec = QString::fromLocal8Bit(upf.readAll()).split(' ').first().toDouble();
    if (uptimeSec > 30 * 86400) {
        findings.append({Severity::Warning,
            QString("System uptime > 30 days (%1 days)")
                .arg(static_cast<int>(uptimeSec / 86400)),
            "Consider rebooting to apply pending kernel updates."});
    }

    // swap
    QFile f("/proc/meminfo");
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        long long swapTotal = 0;
        QTextStream ts(&f);
        QString line;
        while (ts.readLineInto(&line)) {
            if (line.startsWith("SwapTotal:")) {
                const QStringList sp = line.split(QRegularExpression(R"(\s+)"));
                if (sp.size() > 1) swapTotal = sp[1].toLongLong();
            }
        }
        if (swapTotal == 0)
            findings.append({Severity::Info, "No swap configured", "System has no swap space."});
    }

    return findings;
}

QVector<DiagnosticFinding> run(const CpuData& cpu,
                               const QVector<DiskPartitionData>& parts,
                               const QVector<ProcessData>& procs) {
    QString out;
    bool ok = runBlocking(systemdCommand(), out);
    QVector<DiagnosticFinding> findings{systemdFinding(ok, out)};
    out.clear();
    ok = runBlocking(journalCommand(), out);
    findings.append(journalFinding(ok, out));
    findings += localFindings(cpu, parts, procs);
    return findings;
}

} // namespace Diagnostics
