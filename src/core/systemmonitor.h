#pragma once

#include <QObject>
#include <QThread>
#include <QTimer>
#include <QMutex>
#include <QHash>
#include <QProcess>
#include <QPointer>
#include <optional>
#include "datastructs.h"

class SystemMonitorWorker : public QObject {
    Q_OBJECT
public:
    // what a poll reads. the gui wants everything, the cli only what it prints
    enum Source {
        Cpu = 1, Memory = 2, Gpu = 4, Disk = 8, Network = 16,
        Processes = 32, System = 64, Nethogs = 128,
        AllSources = 255
    };

    explicit SystemMonitorWorker(QObject* parent = nullptr, int sources = AllSources);

public slots:
    void initialize();
    void poll();

signals:
    void cpuDataReady(CpuData data);
    void memoryDataReady(MemoryData data);
    void gpuDataReady(GpuData data);
    void diskDataReady(QVector<DiskPartitionData> partitions, QVector<DiskDeviceData> devices);
    void networkDataReady(QVector<NetworkInterfaceData> interfaces);
    void processDataReady(QVector<ProcessData> processes);
    void systemInfoReady(SystemInfo info);

private:
    struct RawCpuStat {
        long long user{0}, nice{0}, system{0}, idle{0},
                  iowait{0}, irq{0}, softirq{0}, steal{0};
        long long total() const {
            return user + nice + system + idle + iowait + irq + softirq + steal;
        }
        long long idleTotal() const { return idle + iowait; }
    };

    struct ProcTimes {
        long long ticks{0};
    };

    struct DiskIOState {
        long long readSectors{0};
        long long writeSectors{0};
    };

    struct NetState {
        long long rxBytes{0};
        long long txBytes{0};
    };

    int m_sources{AllSources};

    // last cpu snapshot, needed so usage can be calculated as a delta
    QVector<RawCpuStat> m_prevCpuStats;

    // previous process timing for per-process cpu %
    QHash<int, ProcTimes> m_prevProcTimes;
    long long m_prevPollNs{0};
    long long m_clkTck{100};

    // previous disk counters for bytes/sec math
    QHash<QString, DiskIOState> m_prevDiskIO;
    long long m_prevDiskNs{0};

    // previous network counters for speed math
    QHash<QString, NetState> m_prevNetStats;
    long long m_prevNetNs{0};

    // short histories that feed the little graphs
    QVector<double> m_cpuHistory;
    QVector<double> m_memHistory;
    QVector<double> m_gpuTempHistory;
    QHash<QString, QVector<double>> m_netDownHistory;
    QHash<QString, QVector<double>> m_netUpHistory;

    // static machine info we only need to discover once
    bool m_cpuInfoCached{false};
    QString m_cpuModel;
    QString m_cpuArch;
    int m_physCores{0};
    int m_logCores{0};

    // gpu detection result cache
    bool m_gpuSearchDone{false};
    QString m_gpuHwmonPath;
    QString m_gpuDriver;
    QString m_gpuDrmPath;
    bool m_gpuNvidiaSmi{false};

    // iface -> ip cache so we do not shell out every poll
    QHash<QString, QString> m_ifaceIPs;
    long long m_lastIPRefreshNs{0};

    // uid lookup cache, because repeating getpwuid all day is silly
    QHash<int, QString> m_uidCache;

    // short swap trend, same idea as m_memHistory
    QVector<double> m_swapHistory;

    // network usage per process: nethogs runs as a child that keeps running
    // and streams "prog/pid/uid<TAB>sent_KBps<TAB>recv_KBps" lines that we
    // parse as they come in. optional, stays unavailable if the binary is
    // missing or it can't get packet capture rights, and we never retry it
    // over and over.
    QProcess* m_nethogsProc{nullptr};
    bool m_nethogsTried{false};
    QString m_nethogsLineBuf;
    QHash<int, QPair<double, double>> m_pidNetRatesKBps; // pid -> (sent, recv)

    // gpu busy time per process, read from /proc/<pid>/fdinfo (amdgpu/i915 only,
    // nvidia-smi has no such counter per fd so we only get vram for it below)
    QHash<int, long long> m_prevGpuBusyNs;
    long long m_prevGpuBusyNs_time{0};

    void readCpuData();
    void readMemoryData();
    void readGpuData();
    void readDiskData();
    void readNetworkData();
    void readProcessData();
    void readSystemInfo();

    RawCpuStat parseCpuStatLine(const QStringList& parts);
    void detectGpu();
    void refreshIPAddresses();
    void startNethogs();
    void dropNethogs();
    void readCpuTemps(CpuData& data);
    void parseNethogsOutput();
    void readProcessGpuUsage(QHash<int, double>& gpuPct, QHash<int, long long>& gpuMemMB);
    QString uidToUsername(int uid);
    QString readFile(const QString& path);
    long long readFileLong(const QString& path, long long def = -1);
    long long monoNs();

    static constexpr int HISTORY_LEN = 60;
    static void pushHistory(QVector<double>& hist, double val) {
        hist.append(val);
        if (hist.size() > HISTORY_LEN) hist.removeFirst();
    }
};

class SystemMonitor : public QObject {
    Q_OBJECT
public:
    static SystemMonitor& instance();

    void start(int intervalMs = 2000);
    void stop();
    // stop polling and join the worker thread, runs on aboutToQuit
    void shutdown();
    // re-emit the last sample of everything, for freshly built widgets
    void replay();
    int interval() const { return m_intervalMs; }

signals:
    void cpuDataUpdated(CpuData data);
    void memoryDataUpdated(MemoryData data);
    void gpuDataUpdated(GpuData data);
    void diskDataUpdated(QVector<DiskPartitionData> partitions, QVector<DiskDeviceData> devices);
    void networkDataUpdated(QVector<NetworkInterfaceData> interfaces);
    void processDataUpdated(QVector<ProcessData> processes);
    void systemInfoUpdated(SystemInfo info);

    void triggerPoll();

private:
    explicit SystemMonitor(QObject* parent = nullptr);
    ~SystemMonitor() override;

    QThread m_thread;
    QPointer<SystemMonitorWorker> m_worker;
    std::optional<CpuData> m_lastCpu;
    std::optional<MemoryData> m_lastMemory;
    std::optional<GpuData> m_lastGpu;
    std::optional<std::pair<QVector<DiskPartitionData>, QVector<DiskDeviceData>>> m_lastDisk;
    std::optional<QVector<NetworkInterfaceData>> m_lastNetwork;
    std::optional<QVector<ProcessData>> m_lastProcesses;
    std::optional<SystemInfo> m_lastInfo;
    QTimer* m_timer{nullptr};
    int m_intervalMs{2000};
};
