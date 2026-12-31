#include "common.h"

#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <pwd.h>

#include "core/connections.h"
#include "core/diagnostics.h"
#include "core/format.h"
#include "core/processdetails.h"
#include "core/processidentity.h"
#include "core/sampler.h"

namespace Cli {

using W = SystemMonitorWorker;

namespace {
QString pct(double v) { return v < 0 ? "-" : QString::number(v, 'f', 1) + '%'; }
QString temp(double v) { return v < 0 ? "-" : QString::number(v, 'f', 1) + " C"; }
QString kib(long long kb) { return Format::bytes(kb * 1024); }
QString perSec(long long b) { return Format::bytes(b) + "/s"; }
QString withUnit(double v, const QString& unit, int decimals = 0) {
    return v < 0 ? "-" : QString::number(v, 'f', decimals) + ' ' + unit;
}

QString loadText(double a, double b, double c) {
    return QString("%1 %2 %3").arg(a, 0, 'f', 2).arg(b, 0, 'f', 2).arg(c, 0, 'f', 2);
}

QString vramText(const GpuData& g) {
    if (g.vramUsedMB < 0 || g.vramTotalMB < 0) return "-";
    return QString("%1 / %2 MiB").arg(g.vramUsedMB).arg(g.vramTotalMB);
}

QJsonValue gpuJson(const GpuData& g) {
    return QJsonObject{
        {"available", g.available},
        {"driver", g.available ? QJsonValue(g.driverName) : QJsonValue()},
        {"tempC", orNull(g.tempEdge)},
        {"tempJunctionC", orNull(g.tempJunction)},
        {"tempMemoryC", orNull(g.tempMemory)},
        {"fanRpm", orNull(static_cast<long long>(g.fanRpm))},
        {"fanPercent", orNull(static_cast<long long>(g.fanPercent))},
        {"powerW", orNull(g.powerDraw)},
        {"powerCapW", orNull(g.powerCap)},
        {"shaderClockMHz", orNull(g.shaderClockMHz)},
        {"memoryClockMHz", orNull(g.memClockMHz)},
        {"voltageV", orNull(g.voltage)},
        {"vramUsedMiB", orNull(g.vramUsedMB)},
        {"vramTotalMiB", orNull(g.vramTotalMB)}};
}

QJsonArray partitionsJson(const QVector<DiskPartitionData>& parts) {
    QJsonArray a;
    for (const auto& p : parts)
        a.append(QJsonObject{
            {"device", p.device}, {"mountPoint", p.mountPoint}, {"fsType", p.fsType},
            {"totalBytes", orNull(p.totalBytes)}, {"usedBytes", orNull(p.usedBytes)},
            {"freeBytes", orNull(p.freeBytes)}, {"usagePercent", p.usagePercent}});
    return a;
}

QJsonArray devicesJson(const QVector<DiskDeviceData>& devs) {
    QJsonArray a;
    for (const auto& d : devs)
        a.append(QJsonObject{
            {"device", d.device}, {"readBytesPerSec", orNull(d.readBytesPerSec)},
            {"writeBytesPerSec", orNull(d.writeBytesPerSec)}, {"tempC", orNull(d.tempCelsius)}});
    return a;
}

QJsonArray interfacesJson(const QVector<NetworkInterfaceData>& ifaces) {
    QJsonArray a;
    for (const auto& n : ifaces)
        a.append(QJsonObject{
            {"name", n.name}, {"up", n.isUp},
            {"ipv4", n.ipAddress.isEmpty() ? QJsonValue() : QJsonValue(n.ipAddress)},
            {"downloadBytesPerSec", orNull(n.downloadBytesPerSec)},
            {"uploadBytesPerSec", orNull(n.uploadBytesPerSec)},
            {"totalDownloadBytes", orNull(n.totalDownloadBytes)},
            {"totalUploadBytes", orNull(n.totalUploadBytes)}});
    return a;
}

QString userName(const QString& user) {
    bool numeric = false;
    const uint uid = user.toUInt(&numeric);
    if (!numeric) return user;
    const passwd* pw = getpwuid(uid);
    return pw ? QString::fromLocal8Bit(pw->pw_name) : user;
}
} // namespace

QJsonValue systemJson(const SystemInfo& s) {
    return QJsonObject{
        {"hostname", s.hostname}, {"kernel", s.kernelVersion},
        {"uptimeSeconds", orNull(s.uptimeSeconds)},
        {"loadAverage", QJsonArray{s.loadAvg1, s.loadAvg5, s.loadAvg15}}};
}

QJsonValue cpuJson(const CpuData& c) {
    QJsonArray cores;
    for (const auto& core : c.cores)
        cores.append(QJsonObject{
            {"cpu", core.coreId}, {"usagePercent", core.usagePercent},
            {"freqKHz", core.freqKHz > 0 ? orNull(core.freqKHz) : QJsonValue()},
            {"tempC", orNull(core.tempCelsius)}});
    return QJsonObject{
        {"model", c.modelName}, {"architecture", c.architecture},
        {"physicalCores", c.physicalCores}, {"logicalCores", c.logicalCores},
        {"usagePercent", c.overallUsage}, {"packageTempC", orNull(c.packageTemp)},
        {"loadAverage", QJsonArray{c.loadAvg1, c.loadAvg5, c.loadAvg15}},
        {"cores", cores}};
}

QJsonValue memoryJson(const MemoryData& m) {
    return QJsonObject{
        {"totalBytes", orNull(m.totalKB * 1024)}, {"usedBytes", orNull(m.usedKB * 1024)},
        {"freeBytes", orNull(m.freeKB * 1024)}, {"availableBytes", orNull(m.availableKB * 1024)},
        {"buffersBytes", orNull(m.buffersKB * 1024)}, {"cachedBytes", orNull(m.cachedKB * 1024)},
        {"usagePercent", m.usagePercent},
        {"swapTotalBytes", orNull(m.swapTotalKB * 1024)}, {"swapUsedBytes", orNull(m.swapUsedKB * 1024)},
        {"swapUsagePercent", m.swapTotalKB > 0 ? QJsonValue(m.swapUsagePercent) : QJsonValue()}};
}

// ── overview, cpu, mem, gpu, disk, net ────────────────────────────────────────

int cmdOverview(const Options& o) {
    Sampler sampler(W::Cpu | W::Memory | W::Gpu | W::Disk | W::Network | W::System);
    const Snapshot& s = sampler.sample(o.interval);

    if (o.json) {
        printJson("overview", QJsonObject{
            {"system", systemJson(s.system)}, {"cpu", cpuJson(s.cpu)},
            {"memory", memoryJson(s.memory)}, {"gpu", gpuJson(s.gpu)},
            {"filesystems", partitionsJson(s.partitions)}, {"interfaces", interfacesJson(s.interfaces)}});
        return Ok;
    }

    const MemoryData& m = s.memory;
    long long down = 0, up = 0;
    for (const auto& n : s.interfaces) { down += n.downloadBytesPerSec; up += n.uploadBytesPerSec; }

    QVector<QPair<QString, QString>> pairs{
        {"Host", s.system.hostname},
        {"Kernel", s.system.kernelVersion},
        {"Uptime", Format::uptime(s.system.uptimeSeconds)},
        {"Load", loadText(s.system.loadAvg1, s.system.loadAvg5, s.system.loadAvg15)},
        {"CPU", QString("%1  %2  (%3)").arg(pct(s.cpu.overallUsage), temp(s.cpu.packageTemp), s.cpu.modelName)},
        {"Memory", QString("%1 / %2  (%3)").arg(kib(m.usedKB), kib(m.totalKB), pct(m.usagePercent))},
        {"Swap", m.swapTotalKB > 0
            ? QString("%1 / %2  (%3)").arg(kib(m.swapUsedKB), kib(m.swapTotalKB), pct(m.swapUsagePercent))
            : "none"},
        {"GPU", s.gpu.available ? QString("%1  %2").arg(s.gpu.driverName, temp(s.gpu.tempEdge)) : "none detected"},
        {"Network", QString("down %1  up %2").arg(perSec(down), perSec(up))}};
    for (const auto& p : s.partitions)
        pairs.append({"Disk " + p.mountPoint,
                      QString("%1 / %2  (%3)").arg(Format::bytes(p.usedBytes), Format::bytes(p.totalBytes),
                                                   pct(p.usagePercent))});
    printPairs(o, pairs);
    return Ok;
}

int cmdCpu(const Options& o) {
    Sampler sampler(W::Cpu);
    const CpuData& c = sampler.sample(o.interval).cpu;
    if (c.cores.isEmpty()) { printError("cannot read /proc/stat"); return Failure; }
    if (o.json) { printJson("cpu", cpuJson(c)); return Ok; }

    printPairs(o, {
        {"Model", c.modelName},
        {"Arch", c.architecture},
        {"Cores", QString("%1 physical, %2 logical").arg(c.physicalCores).arg(c.logicalCores)},
        {"Usage", pct(c.overallUsage)},
        {"Temp", temp(c.packageTemp)},
        {"Load", loadText(c.loadAvg1, c.loadAvg5, c.loadAvg15)}});
    print();

    Table t({">CPU", ">Usage", ">MHz", ">Temp"});
    for (const auto& core : c.cores)
        t.add({QString::number(core.coreId), pct(core.usagePercent),
               core.freqKHz > 0 ? QString::number(core.freqKHz / 1000) : "-", temp(core.tempCelsius)});
    t.print(o);
    return Ok;
}

int cmdMem(const Options& o) {
    Sampler sampler(W::Memory);
    const MemoryData& m = sampler.poll().memory;
    if (m.totalKB <= 0) { printError("cannot read /proc/meminfo"); return Failure; }
    if (o.json) { printJson("mem", memoryJson(m)); return Ok; }

    printPairs(o, {
        {"Total", kib(m.totalKB)},
        {"Used", QString("%1  (%2)").arg(kib(m.usedKB), pct(m.usagePercent))},
        {"Free", kib(m.freeKB)},
        {"Available", kib(m.availableKB)},
        {"Buff/cache", kib(m.buffersKB + m.cachedKB)},
        {"Swap", m.swapTotalKB > 0
            ? QString("%1 / %2  (%3)").arg(kib(m.swapUsedKB), kib(m.swapTotalKB), pct(m.swapUsagePercent))
            : "none"}});
    return Ok;
}

int cmdGpu(const Options& o) {
    Sampler sampler(W::Gpu);
    const GpuData& g = sampler.poll().gpu;
    if (o.json) { printJson("gpu", gpuJson(g)); return Ok; }
    if (!g.available) { print("no supported gpu detected"); return Ok; }

    printPairs(o, {
        {"Driver", g.driverName},
        {"Temp", temp(g.tempEdge)},
        {"Junction", temp(g.tempJunction)},
        {"Memory temp", temp(g.tempMemory)},
        {"Fan", g.fanRpm >= 0 ? withUnit(g.fanRpm, "rpm") : withUnit(g.fanPercent, "%")},
        {"Power", withUnit(g.powerDraw, "W", 1)},
        {"Power cap", withUnit(g.powerCap, "W", 1)},
        {"Shader clock", withUnit(g.shaderClockMHz, "MHz")},
        {"Memory clock", withUnit(g.memClockMHz, "MHz")},
        {"Voltage", withUnit(g.voltage, "V", 3)},
        {"VRAM", vramText(g)}});
    return Ok;
}

int cmdDisk(const Options& o) {
    Sampler sampler(W::Disk);
    const Snapshot& s = sampler.sample(o.interval);
    if (o.json) {
        printJson("disk", QJsonObject{{"filesystems", partitionsJson(s.partitions)},
                                      {"devices", devicesJson(s.devices)}});
        return Ok;
    }

    Table fs({"Mount", "Device", "Type", ">Size", ">Used", ">Free", ">Use%"});
    for (const auto& p : s.partitions)
        fs.add({p.mountPoint, p.device, p.fsType, Format::bytes(p.totalBytes), Format::bytes(p.usedBytes),
                Format::bytes(p.freeBytes), pct(p.usagePercent)});
    fs.print(o);
    print();

    Table io({"Block device", ">Read", ">Write", ">Temp"});
    for (const auto& d : s.devices)
        io.add({d.device, perSec(d.readBytesPerSec), perSec(d.writeBytesPerSec), temp(d.tempCelsius)});
    io.print(o);
    return Ok;
}

int cmdNet(const Options& o) {
    Sampler sampler(W::Network);
    const Snapshot& s = sampler.sample(o.interval);
    if (o.json) { printJson("net", interfacesJson(s.interfaces)); return Ok; }

    Table t({"Interface", "State", "IPv4", ">Down", ">Up", ">Received", ">Sent"});
    for (const auto& n : s.interfaces)
        t.add({n.name, n.isUp ? "up" : "down", n.ipAddress.isEmpty() ? "-" : n.ipAddress,
               perSec(n.downloadBytesPerSec), perSec(n.uploadBytesPerSec),
               Format::bytes(n.totalDownloadBytes), Format::bytes(n.totalUploadBytes)});
    t.print(o);
    return Ok;
}

int cmdConnections(const Options& o) {
    QVector<Connection> list;
    for (const Connection& c : readConnections()) {
        if (o.listening && c.state != "LISTEN" && c.state != "UNCONN") continue;
        // "tcp" covers tcp6 too, "tcp6" only itself
        if (!o.proto.isEmpty() && c.proto != o.proto && c.proto != o.proto + '6') continue;
        if (!o.filter.isEmpty()) {
            const QString all = QStringList{c.proto, c.local, c.remote, c.state,
                c.pid >= 0 ? QString::number(c.pid) : QString(), c.process}.join('\n');
            if (!all.contains(o.filter, Qt::CaseInsensitive)) continue;
        }
        list.append(c);
    }
    std::stable_sort(list.begin(), list.end(),
                     [](const Connection& a, const Connection& b) { return a.state < b.state; });

    if (o.json) {
        QJsonArray a;
        for (const auto& c : list)
            a.append(QJsonObject{
                {"proto", c.proto}, {"local", c.local}, {"remote", c.remote}, {"state", c.state},
                {"pid", orNull(static_cast<long long>(c.pid))},
                {"process", c.pid >= 0 ? QJsonValue(c.process) : QJsonValue()}});
        printJson("connections", a);
        return Ok;
    }

    Table t({"Proto", "Local", "Remote", "State", ">PID", "Process"});
    for (const auto& c : list)
        t.add({c.proto, c.local, c.remote, c.state, c.pid >= 0 ? QString::number(c.pid) : "-",
               c.pid >= 0 ? c.process : "-"});
    t.print(o);
    return Ok;
}

// ── processes ─────────────────────────────────────────────────────────────────

QVector<Row> selectProcesses(const Options& o, const QVector<ProcessData>& all) {
    const QString user = o.user.isEmpty() ? QString() : userName(o.user);
    QVector<ProcessData> list;
    for (const auto& p : all) {
        if (!o.kernel && p.isKernelThread) continue;
        if (!user.isEmpty() && p.user != user) continue;
        if (!o.filter.isEmpty() && !p.name.contains(o.filter, Qt::CaseInsensitive) &&
            !QString::number(p.pid).contains(o.filter)) continue;
        list.append(p);
    }

    // numbers for load go biggest first, ids and names smallest first
    const auto less = [&o](const ProcessData& a, const ProcessData& b) {
        if (o.sort == "cpu" && a.cpuPercent != b.cpuPercent) return a.cpuPercent > b.cpuPercent;
        if (o.sort == "mem" && a.memBytes != b.memBytes) return a.memBytes > b.memBytes;
        if (o.sort == "gpu" && a.gpuUsagePercent != b.gpuUsagePercent) return a.gpuUsagePercent > b.gpuUsagePercent;
        if (o.sort == "name") {
            const int c = a.name.compare(b.name, Qt::CaseInsensitive);
            if (c) return c < 0;
        }
        if (o.sort == "user" && a.user != b.user) return a.user < b.user;
        return a.pid < b.pid;
    };
    std::sort(list.begin(), list.end(), less);
    if (o.reverse) std::reverse(list.begin(), list.end());

    QVector<Row> rows;
    if (!o.tree) {
        for (const auto& p : std::as_const(list)) rows.append({p, 0});
        return rows;
    }

    QSet<int> pids;
    for (const auto& p : std::as_const(list)) pids.insert(p.pid);
    QHash<int, QVector<int>> children; // parent pid -> index into list, 0 holds the roots
    for (int i = 0; i < list.size(); ++i) {
        const bool hasParent = list[i].ppid != list[i].pid && pids.contains(list[i].ppid);
        children[hasParent ? list[i].ppid : 0].append(i);
    }
    QVector<QPair<int, int>> stack; // index, depth
    const auto push = [&](int parent, int depth) {
        const auto kids = children.value(parent);
        for (auto it = kids.crbegin(); it != kids.crend(); ++it) stack.append({*it, depth});
    };
    push(0, 0);
    while (!stack.isEmpty()) {
        const auto [i, depth] = stack.takeLast();
        rows.append({list[i], depth});
        push(list[i].pid, depth + 1);
    }
    return rows;
}

QStringList processLines(const Options& o, const QVector<Row>& rows, int width) {
    Table t({">PID", "User", ">CPU%", ">MEM%", ">Memory", "S", "Start", ">GPU%", "Name"});
    for (const auto& [p, depth] : rows)
        t.add({QString::number(p.pid), p.user, QString::number(p.cpuPercent, 'f', 1),
               QString::number(p.memPercent, 'f', 1), Format::bytes(p.memBytes), p.status, p.startTime,
               p.gpuUsagePercent < 0 ? "-" : QString::number(p.gpuUsagePercent, 'f', 1),
               QString(depth * 2, ' ') + p.name});
    return t.lines(o, width);
}

QJsonValue processJson(const ProcessData& p) {
    return QJsonObject{
        {"pid", p.pid}, {"ppid", p.ppid}, {"name", p.name}, {"user", p.user},
        {"cpuPercent", p.cpuPercent}, {"memBytes", orNull(p.memBytes)}, {"memPercent", p.memPercent},
        {"state", p.status}, {"started", p.startTime}, {"kernelThread", p.isKernelThread},
        {"gpuPercent", orNull(p.gpuUsagePercent)}, {"gpuMemBytes", orNull(p.gpuMemBytes)},
        {"netDownBytesPerSec", orNull(p.netDownBytesPerSec)},
        {"netUpBytesPerSec", orNull(p.netUpBytesPerSec)}};
}

int cmdProcesses(const Options& o) {
    Sampler sampler(W::Processes);
    const Snapshot& s = sampler.sample(o.interval);
    if (s.processes.isEmpty()) { printError("cannot read /proc"); return Failure; }

    QVector<Row> rows = selectProcesses(o, s.processes);
    if (o.limit >= 0 && rows.size() > o.limit) rows.resize(o.limit);

    if (o.json) {
        QJsonArray a;
        for (const auto& r : rows) {
            QJsonObject obj = processJson(r.p).toObject();
            if (o.tree) obj["depth"] = r.depth;
            a.append(obj);
        }
        printJson("processes", a);
        return Ok;
    }
    for (const QString& line : processLines(o, rows, terminalWidth())) print(line);
    return Ok;
}

int cmdProcess(const Options& o) {
    bool ok = false;
    // also takes the PID:STARTTICKS token this command prints
    const QString target = o.args.value(0);
    const int pid = target.section(':', 0, 0).toInt(&ok);
    const QByteArray wanted = target.section(':', 1).toLatin1();
    if (o.args.size() != 1 || !ok || pid <= 0) {
        printError("usage: archvital process <pid>");
        return Usage;
    }
    const QString gone = QString("no such process: %1").arg(pid);
    const QByteArray ticks = processStartTicks(pid);
    if (ticks.isEmpty() || (!wanted.isEmpty() && ticks != wanted)) { printError(gone); return NoProcess; }

    Sampler sampler(W::Processes);
    const Snapshot& s = sampler.sample(o.interval);
    const auto it = std::find_if(s.processes.cbegin(), s.processes.cend(),
                                 [pid](const ProcessData& p) { return p.pid == pid; });
    const ProcessDetails d = readProcessDetails(pid);
    // the pid may have exited or been reused while we were reading
    if (it == s.processes.cend() || processStartTicks(pid) != ticks) { printError(gone); return NoProcess; }

    const QString identity = QString("%1:%2").arg(pid).arg(QString::fromLatin1(ticks));
    if (o.json) {
        const auto orNil = [](const QString& v) { return v.isEmpty() ? QJsonValue() : QJsonValue(v); };
        QJsonObject obj = processJson(*it).toObject();
        obj["identity"] = identity;
        obj["stateText"] = orNil(d.state);
        obj["threads"] = d.threads.isEmpty() ? QJsonValue() : QJsonValue(d.threads.toInt());
        obj["nice"] = d.nice;
        obj["peakMemBytes"] = d.peakMemory.isEmpty()
            ? QJsonValue() : orNull(d.peakMemory.section(' ', 0, 0).toLongLong() * 1024);
        obj["openFiles"] = orNull(static_cast<long long>(d.openFiles));
        obj["executable"] = orNil(d.executable);
        obj["directory"] = orNil(d.directory);
        obj["command"] = orNil(d.command);
        printJson("process", obj);
        return Ok;
    }

    const auto orDash = [](const QString& v) { return v.isEmpty() ? QString("-") : v; };
    printPairs(o, {
        {"Name", it->name},
        {"Identity", identity},
        {"State", orDash(d.state)},
        {"User", it->user},
        {"Parent PID", orDash(d.ppid)},
        {"Threads", orDash(d.threads)},
        {"Nice", QString::number(d.nice)},
        {"CPU", pct(it->cpuPercent)},
        {"Memory", orDash(d.memory)},
        {"Peak memory", orDash(d.peakMemory)},
        {"Started", it->startTime},
        {"Open files", d.openFiles >= 0 ? QString::number(d.openFiles) : "no access"},
        {"Executable", d.executable.isEmpty() ? "no access" : d.executable},
        {"Directory", d.directory.isEmpty() ? "no access" : d.directory},
        {"Command", orDash(d.command)}});
    return Ok;
}

// ── kill ──────────────────────────────────────────────────────────────────────

static int signalNumber(QString name) {
    bool numeric = false;
    const int n = name.toInt(&numeric);
    if (numeric) return n >= 0 && n <= SIGRTMAX ? n : -1;
    name = name.toUpper();
    if (name.startsWith("SIG")) name = name.mid(3);
    static const QHash<QString, int> names{
        {"HUP", SIGHUP}, {"INT", SIGINT}, {"QUIT", SIGQUIT}, {"ILL", SIGILL}, {"TRAP", SIGTRAP},
        {"ABRT", SIGABRT}, {"BUS", SIGBUS}, {"FPE", SIGFPE}, {"KILL", SIGKILL}, {"USR1", SIGUSR1},
        {"SEGV", SIGSEGV}, {"USR2", SIGUSR2}, {"PIPE", SIGPIPE}, {"ALRM", SIGALRM}, {"TERM", SIGTERM},
        {"CHLD", SIGCHLD}, {"CONT", SIGCONT}, {"STOP", SIGSTOP}, {"TSTP", SIGTSTP}, {"TTIN", SIGTTIN},
        {"TTOU", SIGTTOU}, {"URG", SIGURG}, {"XCPU", SIGXCPU}, {"XFSZ", SIGXFSZ}, {"VTALRM", SIGVTALRM},
        {"PROF", SIGPROF}, {"WINCH", SIGWINCH}, {"IO", SIGIO}, {"PWR", SIGPWR}, {"SYS", SIGSYS}};
    return names.value(name, -1);
}

int cmdKill(const Options& o) {
    const int sig = signalNumber(o.signal);
    if (sig < 0) { printError("unknown signal: " + o.signal); return Usage; }
    if (o.args.isEmpty()) { printError("usage: archvital kill [-s signal] <pid[:ticks]>..."); return Usage; }

    // check every target before the first signal goes out
    QVector<QPair<int, QByteArray>> targets;
    for (const QString& arg : o.args) {
        const QStringList parts = arg.split(':');
        bool pidOk = false, ticksOk = true;
        const int pid = parts[0].toInt(&pidOk);
        if (parts.size() == 2) parts[1].toULongLong(&ticksOk);
        // 0 and negative numbers would address whole process groups
        if (parts.size() > 2 || !pidOk || pid <= 0 || !ticksOk) {
            printError("not a pid or pid:ticks: " + arg);
            return Usage;
        }
        targets.append({pid, parts.size() == 2 ? parts[1].toLatin1() : QByteArray()});
    }

    int result = Ok;
    QJsonArray report;
    for (const auto& [pid, given] : std::as_const(targets)) {
        const QByteArray ticks = given.isEmpty() ? processStartTicks(pid) : given;
        QString error;
        int code = Ok;
        if (!signalProcess(pid, ticks, sig)) {
            const int err = errno;
            if (err == ESRCH) {
                code = NoProcess;
                error = !given.isEmpty() && !processStartTicks(pid).isEmpty()
                    ? "identity mismatch, the pid now belongs to another process" : "no such process";
            } else {
                code = err == EPERM ? Denied : Failure;
                error = QString::fromLocal8Bit(std::strerror(err));
            }
            if (result == Ok) result = code;
        }

        if (o.json)
            report.append(QJsonObject{{"pid", pid}, {"signal", sig}, {"ok", code == Ok},
                                      {"error", error.isEmpty() ? QJsonValue() : QJsonValue(error)}});
        else if (code == Ok)
            print(QString("sent signal %1 to %2").arg(sig).arg(pid));
        if (code != Ok) printError(QString("%1: %2").arg(pid).arg(error));
    }
    if (o.json) printJson("kill", report);
    return result;
}

// ── diagnostics ───────────────────────────────────────────────────────────────

int cmdDiagnostics(const Options& o) {
    Sampler sampler(W::Cpu | W::Disk | W::Processes);
    const Snapshot& s = sampler.sample(o.interval);
    const auto findings = Diagnostics::run(s.cpu, s.partitions, s.processes);

    using Severity = DiagnosticFinding::Severity;
    int errors = 0, warnings = 0;
    for (const auto& f : findings) {
        errors += f.severity == Severity::Error;
        warnings += f.severity == Severity::Warning;
    }

    if (o.json) {
        QJsonArray a;
        for (const auto& f : findings) {
            const char* sev = f.severity == Severity::Error ? "error" :
                              f.severity == Severity::Warning ? "warning" :
                              f.severity == Severity::Info ? "info" : "ok";
            a.append(QJsonObject{{"severity", sev}, {"title", f.title},
                                 {"details", f.details.isEmpty() ? QJsonValue() : QJsonValue(f.details)}});
        }
        printJson("diagnostics", QJsonObject{{"findings", a}, {"errors", errors}, {"warnings", warnings}});
    } else {
        for (const auto& f : findings) {
            const QString tag =
                f.severity == Severity::Error   ? paint(o, "31", "[ERROR]") + "  " :
                f.severity == Severity::Warning ? paint(o, "33", "[WARN]") + "   " :
                f.severity == Severity::Info    ? paint(o, "36", "[INFO]") + "   " :
                                                  paint(o, "32", "[OK]") + "     ";
            print(tag + clean(f.title));
            if (!f.details.isEmpty())
                for (const QString& line : f.details.split('\n'))
                    print("         " + clean(line));
        }
    }
    return errors || (o.strict && warnings) ? Failure : Ok;
}

} // namespace Cli
