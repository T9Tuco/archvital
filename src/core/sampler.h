#pragma once

#include "datastructs.h"
#include "systemmonitor.h"

struct Snapshot {
    CpuData                      cpu;
    MemoryData                   memory;
    GpuData                      gpu;
    QVector<DiskPartitionData>   partitions;
    QVector<DiskDeviceData>      devices;
    QVector<NetworkInterfaceData> interfaces;
    QVector<ProcessData>         processes;
    SystemInfo                   system;
};

// drives SystemMonitorWorker on the calling thread, without timers or an event loop.
// never starts nethogs
class Sampler {
public:
    explicit Sampler(int sources);
    // one poll. rates and cpu percent are only filled from the second poll on
    const Snapshot& poll();
    // baseline poll, wait, real poll
    const Snapshot& sample(int intervalMs);

private:
    SystemMonitorWorker m_worker;
    Snapshot            m_data;
};
