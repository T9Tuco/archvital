#include "systemmonitor.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QTextStream>
#include <QProcess>
#include <QStringList>
#include <QRegularExpression>

#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <unistd.h>
#include <pwd.h>
#include <time.h>
#include <signal.h>
#include <cerrno>
#include <algorithm>
#include <cstring>

// little file helpers so the rest of the worker stays readable

QString SystemMonitorWorker::readFile(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    return QString::fromLocal8Bit(f.readAll()).trimmed();
}

long long SystemMonitorWorker::readFileLong(const QString& path, long long def) {
    const QString s = readFile(path);
    if (s.isEmpty()) return def;
    bool ok = false;
    long long v = s.toLongLong(&ok);
    return ok ? v : def;
}

long long SystemMonitorWorker::monoNs() {
    struct timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1'000'000'000LL + ts.tv_nsec;
}

QString SystemMonitorWorker::uidToUsername(int uid) {
    if (m_uidCache.contains(uid)) return m_uidCache[uid];
    struct passwd pwd{};
    struct passwd* result = nullptr;
    char buf[512];
    getpwuid_r(static_cast<uid_t>(uid), &pwd, buf, sizeof(buf), &result);
    QString name = result ? QString::fromLocal8Bit(pwd.pw_name) : QString::number(uid);
    m_uidCache[uid] = name;
    return name;
}

// one-time setup stuff lives here

SystemMonitorWorker::SystemMonitorWorker(QObject* parent, int sources)
    : QObject(parent), m_sources(sources) {
    m_clkTck = sysconf(_SC_CLK_TCK);
    if (m_clkTck <= 0) m_clkTck = 100;
}

void SystemMonitorWorker::initialize() {
    // grab the boring static CPU facts once so we do not keep re-reading them
    QFile cpuinfo("/proc/cpuinfo");
    if (cpuinfo.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream s(&cpuinfo);
        QSet<int> physIds;
        QString line;
        while (s.readLineInto(&line)) {
            const auto idx = line.indexOf(':');
            if (idx < 0) continue;
            const QString key = line.left(idx).trimmed();
            const QString val = line.mid(idx + 1).trimmed();
            if (key == "model name" && m_cpuModel.isEmpty())
                m_cpuModel = val;
            if (key == "architecture" && m_cpuArch.isEmpty())
                m_cpuArch = val;
            if (key == "processor")
                m_logCores = val.toInt() + 1;
            if (key == "physical id")
                physIds.insert(val.toInt());
        }
        // some systems do not spell out the arch here, so uname gets the job
        if (m_cpuArch.isEmpty()) {
            struct utsname u{};
            uname(&u);
            m_cpuArch = QString::fromLocal8Bit(u.machine);
        }
        // physical core count is a bit messy, so we piece it together here
        cpuinfo.seek(0);
        QTextStream s2(&cpuinfo);
        QHash<int, int> coreCounts;
        int currentPhysId = 0;
        while (s2.readLineInto(&line)) {
            const auto idx = line.indexOf(':');
            if (idx < 0) continue;
            const QString key = line.left(idx).trimmed();
            const QString val = line.mid(idx + 1).trimmed();
            if (key == "physical id") currentPhysId = val.toInt();
            if (key == "cpu cores") coreCounts[currentPhysId] = val.toInt();
        }
        for (auto c : coreCounts) m_physCores += c;
        if (m_physCores == 0) m_physCores = m_logCores;
        m_cpuInfoCached = true;
    }
    if (m_sources & (Gpu | Processes)) detectGpu();
    if (m_sources & Network) refreshIPAddresses();
    if (m_sources & Nethogs) startNethogs();
}

// quick GPU detective work

void SystemMonitorWorker::detectGpu() {
    m_gpuSearchDone = true;
    const QDir hwmonDir("/sys/class/hwmon");
    const auto entries = hwmonDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& e : entries) {
        const QString base = "/sys/class/hwmon/" + e;
        const QString name = readFile(base + "/name");
        if (name == "amdgpu" || name == "nvidia" || name == "i915") {
            m_gpuHwmonPath = base;
            m_gpuDriver = name;
            break;
        }
    }
    // if hwmon comes up empty, give nvidia-smi a shot
    if (m_gpuHwmonPath.isEmpty()) {
        QProcess p;
        p.start("nvidia-smi", {"--query-gpu=name", "--format=csv,noheader"});
        p.waitForFinished(2000);
        if (p.exitCode() == 0 && !p.readAllStandardOutput().trimmed().isEmpty()) {
            m_gpuNvidiaSmi = true;
            m_gpuDriver = "nvidia-smi";
        }
    }
    // amdgpu keeps VRAM numbers off in the DRM corner
    if (m_gpuDriver == "amdgpu") {
        const QDir drmDir("/sys/class/drm");
        const auto cards = drmDir.entryList(QStringList{"card*"}, QDir::Dirs);
        for (const QString& c : cards) {
            if (!c.contains('-')) {
                const QString p = "/sys/class/drm/" + c + "/device";
                if (QFile::exists(p + "/mem_info_vram_total")) {
                    m_gpuDrmPath = p;
                    break;
                }
            }
        }
    }
}

// one poll, all sections fed

void SystemMonitorWorker::poll() {
    if (m_sources & Cpu)       readCpuData();
    if (m_sources & Memory)    readMemoryData();
    if (m_sources & Gpu)       readGpuData();
    if (m_sources & Disk)      readDiskData();
    if (m_sources & Network)   readNetworkData();
    if (m_sources & Processes) readProcessData();
    if (m_sources & System)    readSystemInfo();

    // network addresses rarely change every tick, so we only refresh sometimes
    if ((m_sources & Network) && monoNs() - m_lastIPRefreshNs > 30'000'000'000LL) {
        refreshIPAddresses();
    }
}

// CPU numbers

SystemMonitorWorker::RawCpuStat
SystemMonitorWorker::parseCpuStatLine(const QStringList& p) {
    RawCpuStat s;
    if (p.size() > 1) s.user    = p[1].toLongLong();
    if (p.size() > 2) s.nice    = p[2].toLongLong();
    if (p.size() > 3) s.system  = p[3].toLongLong();
    if (p.size() > 4) s.idle    = p[4].toLongLong();
    if (p.size() > 5) s.iowait  = p[5].toLongLong();
    if (p.size() > 6) s.irq     = p[6].toLongLong();
    if (p.size() > 7) s.softirq = p[7].toLongLong();
    if (p.size() > 8) s.steal   = p[8].toLongLong();
    return s;
}

void SystemMonitorWorker::readCpuData() {
    QFile f("/proc/stat");
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return;

    QVector<RawCpuStat> newStats;
    QTextStream ts(&f);
    QString line;
    QVector<int> cpuIds;
    while (ts.readLineInto(&line)) {
        if (!line.startsWith("cpu")) break;
        const QStringList parts = line.split(' ', Qt::SkipEmptyParts);
        newStats.append(parseCpuStatLine(parts));
        if (newStats.size() > 1) cpuIds.append(parts[0].mid(3).toInt());
    }

    CpuData data;
    data.modelName    = m_cpuModel;
    data.architecture = m_cpuArch;
    data.physicalCores = m_physCores;
    data.logicalCores  = m_logCores > 0 ? m_logCores : (newStats.size() > 1 ? newStats.size() - 1 : 1);

    if (m_prevCpuStats.isEmpty()) {
        // first sample is just the baseline, otherwise usage math lies to us
        m_prevCpuStats = newStats;
        return;
    }

    if (m_prevCpuStats.size() == newStats.size() && !newStats.isEmpty()) {
        // slot 0 is the whole CPU, everything after that is a real core row
        for (int i = 0; i < newStats.size(); i++) {
            const auto& cur  = newStats[i];
            const auto& prev = m_prevCpuStats[i];
            long long dTotal = cur.total() - prev.total();
            long long dIdle  = cur.idleTotal() - prev.idleTotal();
            double usage = dTotal > 0 ? 100.0 * (dTotal - dIdle) / dTotal : 0.0;
            usage = std::clamp(usage, 0.0, 100.0);

            if (i == 0) {
                data.overallUsage = usage;
            } else {
                CpuCoreData cd;
                // offline cpus are missing from /proc/stat, so take the number from the label
                cd.coreId       = i - 1 < cpuIds.size() ? cpuIds[i - 1] : i - 1;
                cd.usagePercent = usage;
                const QString freqPath = QString(
                    "/sys/devices/system/cpu/cpu%1/cpufreq/scaling_cur_freq").arg(cd.coreId);
                cd.freqKHz = readFileLong(freqPath, 0);
                data.cores.append(cd);
            }
        }
    }

    readCpuTemps(data);

    // classic load average trio from /proc/loadavg
    {
        const QString la = readFile("/proc/loadavg");
        const QStringList lp = la.split(' ', Qt::SkipEmptyParts);
        if (lp.size() >= 3) {
            data.loadAvg1  = lp[0].toDouble();
            data.loadAvg5  = lp[1].toDouble();
            data.loadAvg15 = lp[2].toDouble();
        }
    }

    pushHistory(m_cpuHistory, data.overallUsage);
    data.usageHistory = m_cpuHistory;

    m_prevCpuStats = newStats;
    emit cpuDataReady(data);
}

// temps come from hwmon, assuming the kernel is in a helpful mood
void SystemMonitorWorker::readCpuTemps(CpuData& data) {
    // "Core N" is a physical core, so every sibling thread gets the same reading
    QHash<QPair<int, int>, QVector<int>> siblings; // (package, core id) -> cpu index
    for (int i = 0; i < data.cores.size(); ++i) {
        const QString topo = QString("/sys/devices/system/cpu/cpu%1/topology/").arg(data.cores[i].coreId);
        const int core = static_cast<int>(readFileLong(topo + "core_id", -1));
        const int pkg  = static_cast<int>(readFileLong(topo + "physical_package_id", 0));
        if (core >= 0) siblings[{pkg, core}].append(i);
    }

    const QDir hwmon("/sys/class/hwmon");
    const auto entries = hwmon.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& e : entries) {
        const QString base = "/sys/class/hwmon/" + e;
        const QString name = readFile(base + "/name");
        if (name != "coretemp" && name != "k10temp") continue;

        // core labels are sparse and can go well past temp40 on big chips
        QMap<int, QString> labels; // sorted by sensor number
        for (const QString& file : QDir(base).entryList(QStringList{"temp*_label"}, QDir::Files)) {
            const int ti = file.mid(4, file.indexOf('_') - 4).toInt();
            labels[ti] = readFile(base + "/" + file);
        }

        int package = 0;
        for (const QString& lbl : std::as_const(labels))
            if (lbl.startsWith("Package id ")) package = lbl.mid(11).toInt();

        for (auto it = labels.constBegin(); it != labels.constEnd(); ++it) {
            const QString& lbl = it.value();
            const bool isPackage = lbl.contains("Package", Qt::CaseInsensitive) ||
                                   lbl.contains("Tdie",    Qt::CaseInsensitive) ||
                                   lbl.contains("Tctl",    Qt::CaseInsensitive);
            const bool isCore = lbl.startsWith("Core ");
            if (!isPackage && !isCore) continue;

            const long long raw = readFileLong(QString("%1/temp%2_input").arg(base).arg(it.key()), -1);
            if (raw <= 0) continue;
            if (isPackage) {
                if (data.packageTemp < 0) data.packageTemp = raw / 1000.0;
                continue;
            }
            bool ok = false;
            const int core = lbl.mid(5).toInt(&ok);
            if (!ok) continue;
            for (int cpu : siblings.value({package, core}))
                data.cores[cpu].tempCelsius = raw / 1000.0;
        }
    }
}

// memory numbers are a little opinionated on Linux, so we try to be fair

void SystemMonitorWorker::readMemoryData() {
    QFile f("/proc/meminfo");
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return;

    MemoryData data;
    long long cachedKB = 0;
    long long sReclaimableKB = 0;
    long long shmemKB = 0;
    long long swapFreeKB = 0;
    QTextStream ts(&f);
    QString line;
    while (ts.readLineInto(&line)) {
        const auto c = line.indexOf(':');
        if (c < 0) continue;
        const QString key = line.left(c).trimmed();
        bool ok = false;
        long long val = line.mid(c + 1).trimmed().split(' ').first().toLongLong(&ok);
        if (!ok) continue;
        if      (key == "MemTotal")     data.totalKB     = val;
        else if (key == "MemFree")      data.freeKB      = val;
        else if (key == "MemAvailable") data.availableKB = val;
        else if (key == "Buffers")      data.buffersKB   = val;
        else if (key == "Cached")       cachedKB         = val;
        else if (key == "SReclaimable") sReclaimableKB   = val;
        else if (key == "Shmem")        shmemKB          = val;
        else if (key == "SwapTotal")    data.swapTotalKB = val;
        else if (key == "SwapFree")     swapFreeKB       = val;
    }

    // "buff/cache" is closer to what tools like free show when we subtract shmem again
    data.cachedKB = std::max(0LL, cachedKB + sReclaimableKB - shmemKB);

    // MemAvailable is the sane source for "used" on modern Linux.
    if (data.availableKB > 0) {
        data.usedKB = std::clamp(data.totalKB - data.availableKB, 0LL, data.totalKB);
    } else {
        const long long buffCacheKB = data.buffersKB + data.cachedKB;
        data.usedKB = std::clamp(data.totalKB - data.freeKB - buffCacheKB, 0LL, data.totalKB);
    }

    data.swapUsedKB = std::max(0LL, data.swapTotalKB - swapFreeKB);

    if (data.totalKB > 0) {
        data.usagePercent = std::clamp(100.0 * data.usedKB / data.totalKB, 0.0, 100.0);
    }
    if (data.swapTotalKB > 0) {
        data.swapUsagePercent = std::clamp(100.0 * data.swapUsedKB / data.swapTotalKB, 0.0, 100.0);
    }

    pushHistory(m_memHistory, data.usagePercent);
    data.usageHistory = m_memHistory;
    pushHistory(m_swapHistory, data.swapUsagePercent);
    data.swapUsageHistory = m_swapHistory;
    emit memoryDataReady(data);
}

// GPU numbers, with a few different fallback paths

void SystemMonitorWorker::readGpuData() {
    GpuData data;

    if (!m_gpuSearchDone) detectGpu();

    if (!m_gpuHwmonPath.isEmpty()) {
        data.available  = true;
        data.driverName = m_gpuDriver;
        data.hwmonPath  = m_gpuHwmonPath;

        auto rdTemp = [&](int idx) -> double {
            long long v = readFileLong(
                QString("%1/temp%2_input").arg(m_gpuHwmonPath).arg(idx), -1000);
            return v > -999 ? v / 1000.0 : -1.0;
        };

        if (m_gpuDriver == "amdgpu") {
            data.tempEdge     = rdTemp(1);
            data.tempJunction = rdTemp(2);
            data.tempMemory   = rdTemp(3);

            data.fanRpm = static_cast<int>(
                readFileLong(m_gpuHwmonPath + "/fan1_input", -1));
            long long pwm = readFileLong(m_gpuHwmonPath + "/pwm1", -1);
            if (pwm >= 0) data.fanPercent = static_cast<int>(pwm * 100 / 255);

            long long pAvg = readFileLong(m_gpuHwmonPath + "/power1_average", -1);
            long long pCap = readFileLong(m_gpuHwmonPath + "/power1_cap",     -1);
            if (pAvg >= 0) data.powerDraw = pAvg / 1'000'000.0;
            if (pCap >= 0) data.powerCap  = pCap / 1'000'000.0;

            long long f1 = readFileLong(m_gpuHwmonPath + "/freq1_input", -1);
            long long f2 = readFileLong(m_gpuHwmonPath + "/freq2_input", -1);
            if (f1 >= 0) data.shaderClockMHz = f1 / 1'000'000;
            if (f2 >= 0) data.memClockMHz    = f2 / 1'000'000;

            long long in0 = readFileLong(m_gpuHwmonPath + "/in0_input", -1);
            if (in0 >= 0) data.voltage = in0 / 1000.0;

            if (!m_gpuDrmPath.isEmpty()) {
                long long vt = readFileLong(m_gpuDrmPath + "/mem_info_vram_total", -1);
                long long vu = readFileLong(m_gpuDrmPath + "/mem_info_vram_used",  -1);
                if (vt > 0) data.vramTotalMB = vt / (1024 * 1024);
                if (vu >= 0) data.vramUsedMB  = vu / (1024 * 1024);
            }
        } else {
            // generic hwmon path, not fancy but better than nothing
            data.tempEdge = rdTemp(1);
        }

    } else if (m_gpuNvidiaSmi) {
        // nvidia-smi is slower, but at least it usually tells the truth
        QProcess p;
        p.start("nvidia-smi", {
            "--query-gpu=temperature.gpu,fan.speed,power.draw,power.limit,"
            "clocks.sm,clocks.mem,memory.used,memory.total",
            "--format=csv,noheader,nounits"});
        p.waitForFinished(3000);
        if (p.exitCode() == 0) {
            const QStringList f = QString::fromLocal8Bit(p.readAllStandardOutput())
                .trimmed().split(',');
            data.available  = true;
            data.driverName = "nvidia-smi";
            if (f.size() >= 8) {
                // unsupported fields come back as "[N/A]", keep those at -1
                auto num = [&f](int i) {
                    bool ok = false;
                    const double v = f[i].trimmed().toDouble(&ok);
                    return ok ? v : -1.0;
                };
                data.tempEdge       = num(0);
                data.fanPercent     = static_cast<int>(num(1));
                data.powerDraw      = num(2);
                data.powerCap       = num(3);
                data.shaderClockMHz = static_cast<long long>(num(4));
                data.memClockMHz    = static_cast<long long>(num(5));
                data.vramUsedMB     = static_cast<long long>(num(6));
                data.vramTotalMB    = static_cast<long long>(num(7));
            }
        }
    }

    if (data.tempEdge >= 0) pushHistory(m_gpuTempHistory, data.tempEdge);
    data.tempHistory = m_gpuTempHistory;
    emit gpuDataReady(data);
}

// gpu usage per process, using fdinfo so we don't need any extra tooling.
// amdgpu and i915 expose drm-engine-* busy counters per open fd under
// /proc/<pid>/fdinfo, same trick nvtop and btop use. nvidia's driver has
// no such counter per fd, so nvidia-smi only gets us vram per process
// there, not a usage percent.
// only runs at all once a gpu was actually detected, so machines without
// one pay nothing extra per poll.

void SystemMonitorWorker::readProcessGpuUsage(QHash<int, double>& gpuPct,
                                               QHash<int, long long>& gpuMemMB) {
    if (m_gpuHwmonPath.isEmpty() && !m_gpuNvidiaSmi) return;

    if (m_gpuNvidiaSmi) {
        QProcess p;
        p.start("nvidia-smi", {"--query-compute-apps=pid,used_memory",
                                "--format=csv,noheader,nounits"});
        p.waitForFinished(2000);
        if (p.exitCode() == 0) {
            const auto lines = QString::fromLocal8Bit(p.readAllStandardOutput())
                .split('\n', Qt::SkipEmptyParts);
            for (const QString& line : lines) {
                const QStringList parts = line.split(',');
                if (parts.size() < 2) continue;
                bool ok = false;
                const int pid = parts[0].trimmed().toInt(&ok);
                if (ok) gpuMemMB[pid] = parts[1].trimmed().toLongLong();
            }
        }
        return;
    }

    const long long now = monoNs();
    const double elapsed = m_prevGpuBusyNs_time > 0 ?
        (now - m_prevGpuBusyNs_time) / 1e9 : 0.0;

    QHash<int, long long> newBusy;
    const QDir procDir("/proc");
    for (const QString& e : procDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool ok = false;
        const int pid = e.toInt(&ok);
        if (!ok) continue;

        const QString fdDir = "/proc/" + e + "/fd";
        const QDir fds(fdDir);
        long long busy = 0;
        bool isGpuClient = false;
        for (const QString& fd : fds.entryList(QDir::NoDotAndDotDot)) {
            const QString target = QFile::symLinkTarget(fdDir + "/" + fd);
            if (!target.startsWith("/dev/dri/")) continue;
            isGpuClient = true;
            const QString info = readFile("/proc/" + e + "/fdinfo/" + fd);
            for (const QString& line : info.split('\n', Qt::SkipEmptyParts)) {
                if (!line.startsWith("drm-engine-")) continue;
                const int c = line.indexOf(':');
                if (c < 0) continue;
                bool nsOk = false;
                const long long ns = line.mid(c + 1).trimmed().split(' ').first().toLongLong(&nsOk);
                if (nsOk) busy += ns;
            }
        }
        if (isGpuClient) newBusy[pid] = busy;
    }

    if (elapsed > 0) {
        for (auto it = newBusy.constBegin(); it != newBusy.constEnd(); ++it) {
            if (!m_prevGpuBusyNs.contains(it.key())) continue;
            const double deltaSec = (it.value() - m_prevGpuBusyNs[it.key()]) / 1e9;
            gpuPct[it.key()] = std::clamp(100.0 * deltaSec / elapsed, 0.0, 100.0);
        }
    }

    m_prevGpuBusyNs = newBusy;
    m_prevGpuBusyNs_time = now;
}

// disk usage and io stats

// /proc/mounts writes spaces, tabs and backslashes as octal escapes like \040
static QString decodeMountField(const QString& field) {
    QByteArray in = field.toLocal8Bit(), out;
    for (int i = 0; i < in.size(); ++i) {
        if (in[i] == '\\' && i + 3 < in.size()) {
            bool ok = false;
            const int c = in.mid(i + 1, 3).toInt(&ok, 8);
            if (ok) { out += static_cast<char>(c); i += 3; continue; }
        }
        out += in[i];
    }
    return QString::fromLocal8Bit(out);
}

void SystemMonitorWorker::readDiskData() {
    static const QStringList SKIP_FS = {
        "tmpfs","devtmpfs","proc","sysfs","cgroup","cgroup2","devpts",
        "hugetlbfs","mqueue","pstore","bpf","tracefs","securityfs",
        "ramfs","overlay","autofs","debugfs","configfs","fusectl",
        "fuse.gvfsd-fuse","nsfs","efivarfs","squashfs","iso9660"
    };

    QVector<DiskPartitionData> partitions;

    QFile mounts("/proc/mounts");
    if (mounts.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream ts(&mounts);
        QString line;
        while (ts.readLineInto(&line)) {
            const QStringList p = line.split(' ', Qt::SkipEmptyParts);
            if (p.size() < 3) continue;
            if (SKIP_FS.contains(p[2])) continue;
            const QString mp = decodeMountField(p[1]);
            struct statvfs sv{};
            if (statvfs(mp.toLocal8Bit().constData(), &sv) != 0) continue;
            DiskPartitionData d;
            d.device     = decodeMountField(p[0]);
            d.mountPoint = mp;
            d.fsType     = p[2];
            d.totalBytes = static_cast<long long>(sv.f_blocks) * sv.f_frsize;
            // like df: free is what users can still write, root reserved blocks are not
            d.freeBytes  = static_cast<long long>(sv.f_bavail) * sv.f_frsize;
            d.usedBytes  = d.totalBytes - static_cast<long long>(sv.f_bfree) * sv.f_frsize;
            if (d.totalBytes > 0)
                d.usagePercent = 100.0 * d.usedBytes / std::max(1LL, d.usedBytes + d.freeBytes);
            if (d.totalBytes > 0) partitions.append(d);
        }
    }

    // io rates come from /proc/diskstats, sector math included
    QVector<DiskDeviceData> devices;
    QSet<QString> baseDevs;
    {
        QDir sb("/sys/block");
        const auto entries = sb.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const auto& e : entries) baseDevs.insert(e);
    }

    const long long now = monoNs();
    const double elapsedSec = m_prevDiskNs > 0 ?
        (now - m_prevDiskNs) / 1e9 : 0.0;

    QHash<QString, DiskIOState> newDiskIO;

    QFile dsf("/proc/diskstats");
    if (dsf.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream ts(&dsf);
        QString line;
        while (ts.readLineInto(&line)) {
            const QStringList p = line.split(' ', Qt::SkipEmptyParts);
            if (p.size() < 11) continue;
            const QString name = p[2];
            if (!baseDevs.contains(name)) continue;

            long long rs = p[5].toLongLong();
            long long ws = p[9].toLongLong();
            newDiskIO[name] = {rs, ws};

            DiskDeviceData dd;
            dd.device = name;
            if (elapsedSec > 0 && m_prevDiskIO.contains(name)) {
                const auto& prev = m_prevDiskIO[name];
                dd.readBytesPerSec  =
                    static_cast<long long>((rs - prev.readSectors)  * 512 / elapsedSec);
                dd.writeBytesPerSec =
                    static_cast<long long>((ws - prev.writeSectors) * 512 / elapsedSec);
                dd.readBytesPerSec  = std::max(0LL, dd.readBytesPerSec);
                dd.writeBytesPerSec = std::max(0LL, dd.writeBytesPerSec);
            }
            // only nvme exposes a drive temp here. hwmon "device" points at the
            // controller (nvme0), which owns the block devices nvme0n*
            if (name.startsWith("nvme")) {
                const QDir hwmon("/sys/class/hwmon");
                for (const QString& e : hwmon.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                    const QString hBase = "/sys/class/hwmon/" + e;
                    if (readFile(hBase + "/name") != "nvme") continue;
                    const QString ctrl = QFileInfo(QFile::symLinkTarget(hBase + "/device")).fileName();
                    if (ctrl.isEmpty() || !name.startsWith(ctrl + 'n')) continue;
                    const long long t = readFileLong(hBase + "/temp1_input", -1);
                    if (t > 0) dd.tempCelsius = t / 1000.0;
                    break;
                }
            }
            devices.append(dd);
        }
    }

    m_prevDiskIO  = newDiskIO;
    m_prevDiskNs  = now;

    emit diskDataReady(partitions, devices);
}

// network bits

void SystemMonitorWorker::refreshIPAddresses() {
    m_lastIPRefreshNs = monoNs();
    m_ifaceIPs.clear();

    QProcess p;
    p.start("ip", {"addr", "show"});
    p.waitForFinished(3000);
    if (p.exitCode() != 0) return;

    const QString out = QString::fromLocal8Bit(p.readAllStandardOutput());
    QString currentIface;
    static const QRegularExpression ifaceRe(R"(^\d+:\s+(\S+):)");
    static const QRegularExpression inetRe(R"(^\s+inet\s+(\d+\.\d+\.\d+\.\d+))");

    for (const QString& line : out.split('\n')) {
        auto m = ifaceRe.match(line);
        if (m.hasMatch()) {
            // veth and vlan links show up as "name@peer"
            currentIface = m.captured(1).section('@', 0, 0);
            continue;
        }
        auto m2 = inetRe.match(line);
        if (m2.hasMatch() && !currentIface.isEmpty())
            m_ifaceIPs[currentIface] = m2.captured(1);
    }
}

// network usage per process, via an optional nethogs -t child that keeps
// running in the background. nethogs needs packet capture rights (root, or
// cap_net_raw/cap_net_admin on the binary), so this is just a best try:
// if it's missing or can't start, the network columns per process just
// stay at "unavailable" everywhere else.

void SystemMonitorWorker::startNethogs() {
    if (m_nethogsTried) return;
    m_nethogsTried = true;

    m_nethogsProc = new QProcess(this);
    connect(m_nethogsProc, &QProcess::readyReadStandardOutput,
            this, &SystemMonitorWorker::parseNethogsOutput);
    // binary missing, no permission, or it just quit: rates go back to unavailable
    connect(m_nethogsProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) { dropNethogs(); });
    connect(m_nethogsProc, &QProcess::finished, this, [this] { dropNethogs(); });
    // -t: tracemode (plain lines instead of ncurses), -d: refresh seconds
    m_nethogsProc->start("nethogs", {"-t", "-d", "2"});
}

void SystemMonitorWorker::dropNethogs() {
    m_pidNetRatesKBps.clear();
    m_nethogsLineBuf.clear();
    if (!m_nethogsProc) return;
    m_nethogsProc->deleteLater();
    m_nethogsProc = nullptr;
}

void SystemMonitorWorker::parseNethogsOutput() {
    if (!m_nethogsProc) return;
    m_nethogsLineBuf += QString::fromLocal8Bit(m_nethogsProc->readAllStandardOutput());

    int nl;
    while ((nl = m_nethogsLineBuf.indexOf('\n')) >= 0) {
        const QString line = m_nethogsLineBuf.left(nl).trimmed();
        m_nethogsLineBuf.remove(0, nl + 1);

        if (line.isEmpty()) continue; // just ends the batch, nothing to parse

        if (line == "Refreshing:") {
            // a new batch is about to start, so clear now before refilling.
            // that way pids that stopped sending actually drop out, instead
            // of the fresh data we're about to read getting wiped right after
            m_pidNetRatesKBps.clear();
            continue;
        }

        // "<program path/args>/<pid>/<uid>\t<sent KB/s>\t<received KB/s>", plus
        // an "unknown TCP/0/0" bucket for traffic nethogs can't attribute.
        // pid 0 is never a real process, so we just skip it
        const QStringList cols = line.split('\t');
        if (cols.size() < 3) continue;
        const QStringList idParts = cols[0].split('/');
        if (idParts.size() < 2) continue;

        bool pidOk = false;
        const int pid = idParts[idParts.size() - 2].toInt(&pidOk);
        if (!pidOk || pid <= 0) continue;

        bool sentOk = false, recvOk = false;
        const double sentKBps = cols[1].trimmed().toDouble(&sentOk);
        const double recvKBps = cols[2].trimmed().toDouble(&recvOk);
        if (sentOk && recvOk) m_pidNetRatesKBps[pid] = {sentKBps, recvKBps};
    }
}

void SystemMonitorWorker::readNetworkData() {
    QFile f("/proc/net/dev");
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return;

    const long long now = monoNs();
    const double elapsedSec = m_prevNetNs > 0 ?
        (now - m_prevNetNs) / 1e9 : 0.0;

    QHash<QString, NetState> newStats;
    QVector<NetworkInterfaceData> interfaces;

    QTextStream ts(&f);
    ts.readLine(); ts.readLine(); // skip 2 header lines
    QString line;
    while (ts.readLineInto(&line)) {
        line = line.trimmed();
        const int colon = line.indexOf(':');
        if (colon < 0) continue;
        const QString name = line.left(colon).trimmed();
        if (name == "lo") continue;

        const QStringList parts = line.mid(colon + 1).split(' ', Qt::SkipEmptyParts);
        if (parts.size() < 9) continue;

        long long rxBytes = parts[0].toLongLong();
        long long txBytes = parts[8].toLongLong();
        newStats[name] = {rxBytes, txBytes};

        NetworkInterfaceData nd;
        nd.name = name;
        nd.totalDownloadBytes = rxBytes;
        nd.totalUploadBytes   = txBytes;
        nd.ipAddress          = m_ifaceIPs.value(name, "");

        // operstate is cheap and good enough here
        nd.isUp = readFile("/sys/class/net/" + name + "/operstate") == "up";

        if (elapsedSec > 0 && m_prevNetStats.contains(name)) {
            const auto& prev = m_prevNetStats[name];
            nd.downloadBytesPerSec =
                std::max(0LL, static_cast<long long>((rxBytes - prev.rxBytes) / elapsedSec));
            nd.uploadBytesPerSec   =
                std::max(0LL, static_cast<long long>((txBytes - prev.txBytes) / elapsedSec));
        }

        // keep a tiny history so the graphs have something to chew on
        if (!m_netDownHistory.contains(name))
            m_netDownHistory[name] = QVector<double>();
        if (!m_netUpHistory.contains(name))
            m_netUpHistory[name] = QVector<double>();

        pushHistory(m_netDownHistory[name], static_cast<double>(nd.downloadBytesPerSec));
        pushHistory(m_netUpHistory[name],   static_cast<double>(nd.uploadBytesPerSec));

        nd.downloadHistory = m_netDownHistory[name];
        nd.uploadHistory   = m_netUpHistory[name];

        interfaces.append(nd);
    }

    m_prevNetStats = newStats;
    m_prevNetNs    = now;

    emit networkDataReady(interfaces);
}

// process list and per-process stats

void SystemMonitorWorker::readProcessData() {
    const long long now    = monoNs();
    const double elapsed   = m_prevPollNs > 0 ? (now - m_prevPollNs) / 1e9 : 0.0;

    long long memTotalKB = 0;
    {
        const QString mt = readFile("/proc/meminfo").section('\n', 0, 0);
        const QStringList mtParts = mt.split(QRegularExpression(R"(\s+)"), Qt::SkipEmptyParts);
        if (mtParts.size() > 1) memTotalKB = mtParts[1].toLongLong();
    }
    const long long pageSize = sysconf(_SC_PAGESIZE);

    // read once for the whole poll, there's no reason to open this again for every process
    bool haveBoot = false;
    QDateTime boot;
    {
        QFile upf("/proc/uptime");
        if (upf.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const double upSec = QString::fromLocal8Bit(upf.readAll()).split(' ').first().toDouble();
            boot = QDateTime::currentDateTime().addSecs(-static_cast<qint64>(upSec));
            haveBoot = true;
        }
    }

    QHash<int, double> gpuPct;
    QHash<int, long long> gpuMemMB;
    readProcessGpuUsage(gpuPct, gpuMemMB);

    QVector<ProcessData> result;
    QHash<int, ProcTimes> newTimes;

    const QDir procDir("/proc");
    const auto entries = procDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& e : entries) {
        bool ok = false;
        int pid = e.toInt(&ok);
        if (!ok) continue;

        const QString statPath = "/proc/" + e + "/stat";
        const QString statContent = readFile(statPath);
        if (statContent.isEmpty()) continue;

        int nameStart = statContent.indexOf('(');
        int nameEnd   = statContent.lastIndexOf(')');
        if (nameStart < 0 || nameEnd < 0) continue;

        int pidVal  = statContent.left(nameStart).trimmed().toInt();
        QString procName = statContent.mid(nameStart + 1, nameEnd - nameStart - 1);
        const QStringList rest = statContent.mid(nameEnd + 2).split(' ', Qt::SkipEmptyParts);
        if (rest.size() < 22) continue;

        const QString state = rest[0];
        int ppid    = rest[1].toInt();
        long long utime = rest[11].toLongLong();
        long long stime = rest[12].toLongLong();
        long long starttime = rest[19].toLongLong();
        long long rss       = rest[21].toLongLong(); // kernel gives RSS in pages here

        long long totalTicks = utime + stime;
        newTimes[pid] = {totalTicks};

        double cpuPct = 0.0;
        if (elapsed > 0 && m_prevProcTimes.contains(pid)) {
            long long delta = totalTicks - m_prevProcTimes[pid].ticks;
            cpuPct = (delta / static_cast<double>(m_clkTck)) / elapsed * 100.0;
            cpuPct = std::clamp(cpuPct, 0.0, 100.0 * std::max(1, m_logCores));
        }

        long long memBytes = rss * pageSize;
        double memPct = memTotalKB > 0 ?
            100.0 * (rss * pageSize / 1024) / memTotalKB : 0.0;

        // translate uid once so the table does not look like a prison roster
        QString user;
        {
            const QString statusPath = "/proc/" + e + "/status";
            QFile sf(statusPath);
            if (sf.open(QIODevice::ReadOnly | QIODevice::Text)) {
                QTextStream sts(&sf);
                QString line;
                while (sts.readLineInto(&line)) {
                    if (line.startsWith("Uid:")) {
                        const QStringList uidParts = line.split('\t', Qt::SkipEmptyParts);
                        int uid = uidParts.size() > 1 ? uidParts[1].toInt() : 0;
                        user = uidToUsername(uid);
                        break;
                    }
                }
            }
        }

        // PF_KTHREAD from the stat flags field. an empty cmdline would also hide zombies
        const bool isKernel = rest[6].toULongLong() & 0x00200000;

        ProcessData pd;
        pd.pid            = pidVal;
        pd.ppid           = ppid;
        pd.name           = procName;
        pd.user           = user;
        pd.cpuPercent     = cpuPct;
        pd.memBytes       = memBytes;
        pd.memPercent     = memPct;
        pd.status         = state;
        pd.startTicks     = starttime;
        pd.isKernelThread = isKernel;

        if (haveBoot) {
            const double procStartSec = static_cast<double>(starttime) / m_clkTck;
            const QDateTime procStart = boot.addMSecs(static_cast<qint64>(procStartSec * 1000));
            pd.startTime = procStart.toString("hh:mm");
        }

        if (m_pidNetRatesKBps.contains(pidVal)) {
            const auto& rates = m_pidNetRatesKBps[pidVal];
            pd.netUpBytesPerSec   = static_cast<long long>(rates.first  * 1024);
            pd.netDownBytesPerSec = static_cast<long long>(rates.second * 1024);
        } else if (m_nethogsProc) {
            // nethogs is running but hasn't reported this pid yet, so call it idle, not unavailable
            pd.netUpBytesPerSec = pd.netDownBytesPerSec = 0;
        }

        if (gpuPct.contains(pidVal))    pd.gpuUsagePercent = gpuPct[pidVal];
        if (gpuMemMB.contains(pidVal))  pd.gpuMemBytes      = gpuMemMB[pidVal] * 1024 * 1024;

        result.append(pd);
    }

    m_prevProcTimes = newTimes;
    m_prevPollNs    = now;

    emit processDataReady(result);
}

// basic system info for the overview bits

void SystemMonitorWorker::readSystemInfo() {
    SystemInfo info;

    // hostname first
    {
        char buf[256]{};
        gethostname(buf, sizeof(buf));
        info.hostname = QString::fromLocal8Bit(buf);
    }

    // then the kernel string
    {
        struct utsname u{};
        uname(&u);
        info.kernelVersion = QString::fromLocal8Bit(u.release);
    }

    // uptime is straight from /proc/uptime
    {
        QFile f("/proc/uptime");
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const double up = QString::fromLocal8Bit(f.readAll())
                .split(' ').first().toDouble();
            info.uptimeSeconds = static_cast<long long>(up);
        }
    }

    // same familiar load numbers as the cpu page
    {
        const QString la = readFile("/proc/loadavg");
        const QStringList p = la.split(' ', Qt::SkipEmptyParts);
        if (p.size() >= 3) {
            info.loadAvg1  = p[0].toDouble();
            info.loadAvg5  = p[1].toDouble();
            info.loadAvg15 = p[2].toDouble();
        }
    }

    emit systemInfoReady(info);
}

// singleton wrapper and thread plumbing

SystemMonitor& SystemMonitor::instance() {
    static SystemMonitor inst;
    return inst;
}

SystemMonitor::SystemMonitor(QObject* parent) : QObject(parent) {
    qRegisterMetaType<CpuData>("CpuData");
    qRegisterMetaType<MemoryData>("MemoryData");
    qRegisterMetaType<GpuData>("GpuData");
    qRegisterMetaType<SystemInfo>("SystemInfo");
    qRegisterMetaType<QVector<DiskPartitionData>>("QVector<DiskPartitionData>");
    qRegisterMetaType<QVector<DiskDeviceData>>("QVector<DiskDeviceData>");
    qRegisterMetaType<QVector<NetworkInterfaceData>>("QVector<NetworkInterfaceData>");
    qRegisterMetaType<QVector<ProcessData>>("QVector<ProcessData>");

    m_worker = new SystemMonitorWorker();
    m_worker->moveToThread(&m_thread);

    connect(&m_thread, &QThread::started,
            m_worker, &SystemMonitorWorker::initialize);
    // the worker (and its child processes) dies on its own thread
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(qApp, &QCoreApplication::aboutToQuit, this, &SystemMonitor::shutdown);

    // remember the latest samples for replay()
    connect(this, &SystemMonitor::cpuDataUpdated, this, [this](const CpuData& d){ m_lastCpu = d; });
    connect(this, &SystemMonitor::memoryDataUpdated, this, [this](const MemoryData& d){ m_lastMemory = d; });
    connect(this, &SystemMonitor::gpuDataUpdated, this, [this](const GpuData& d){ m_lastGpu = d; });
    connect(this, &SystemMonitor::diskDataUpdated, this,
            [this](const QVector<DiskPartitionData>& p, const QVector<DiskDeviceData>& d){ m_lastDisk = {{p, d}}; });
    connect(this, &SystemMonitor::networkDataUpdated, this,
            [this](const QVector<NetworkInterfaceData>& d){ m_lastNetwork = d; });
    connect(this, &SystemMonitor::processDataUpdated, this,
            [this](const QVector<ProcessData>& d){ m_lastProcesses = d; });
    connect(this, &SystemMonitor::systemInfoUpdated, this, [this](const SystemInfo& d){ m_lastInfo = d; });
    connect(this, &SystemMonitor::triggerPoll,
            m_worker, &SystemMonitorWorker::poll,
            Qt::QueuedConnection);

    // worker lives off-thread, but the rest of the app wants one simple signal surface
    connect(m_worker, &SystemMonitorWorker::cpuDataReady,
            this, &SystemMonitor::cpuDataUpdated,    Qt::QueuedConnection);
    connect(m_worker, &SystemMonitorWorker::memoryDataReady,
            this, &SystemMonitor::memoryDataUpdated, Qt::QueuedConnection);
    connect(m_worker, &SystemMonitorWorker::gpuDataReady,
            this, &SystemMonitor::gpuDataUpdated,    Qt::QueuedConnection);
    connect(m_worker, &SystemMonitorWorker::diskDataReady,
            this, &SystemMonitor::diskDataUpdated,   Qt::QueuedConnection);
    connect(m_worker, &SystemMonitorWorker::networkDataReady,
            this, &SystemMonitor::networkDataUpdated, Qt::QueuedConnection);
    connect(m_worker, &SystemMonitorWorker::processDataReady,
            this, &SystemMonitor::processDataUpdated, Qt::QueuedConnection);
    connect(m_worker, &SystemMonitorWorker::systemInfoReady,
            this, &SystemMonitor::systemInfoUpdated,  Qt::QueuedConnection);
}

SystemMonitor::~SystemMonitor() {
    shutdown();
    delete m_worker.data(); // only still alive if the thread never ran
}

void SystemMonitor::shutdown() {
    stop();
    m_thread.quit();
    m_thread.wait();
}

void SystemMonitor::replay() {
    if (m_lastCpu)       emit cpuDataUpdated(*m_lastCpu);
    if (m_lastMemory)    emit memoryDataUpdated(*m_lastMemory);
    if (m_lastGpu)       emit gpuDataUpdated(*m_lastGpu);
    if (m_lastDisk)      emit diskDataUpdated(m_lastDisk->first, m_lastDisk->second);
    if (m_lastNetwork)   emit networkDataUpdated(*m_lastNetwork);
    if (m_lastProcesses) emit processDataUpdated(*m_lastProcesses);
    if (m_lastInfo)      emit systemInfoUpdated(*m_lastInfo);
}

void SystemMonitor::start(int intervalMs) {
    m_intervalMs = intervalMs;
    m_thread.start();

    m_timer = new QTimer(this);
    m_timer->setInterval(intervalMs);
    connect(m_timer, &QTimer::timeout, this, [this]{ emit triggerPoll(); });
    // give initialize a tiny head start so the first poll is not half-empty
    QTimer::singleShot(500, this, [this]{ emit triggerPoll(); });
    m_timer->start();
}

void SystemMonitor::stop() {
    if (m_timer) {
        disconnect(m_timer, nullptr, this, nullptr);
        m_timer->stop();
        m_timer->deleteLater();
        m_timer = nullptr;
    }
}
