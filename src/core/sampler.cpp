#include "sampler.h"

#include <QThread>

Sampler::Sampler(int sources)
    : m_worker(nullptr, sources & ~SystemMonitorWorker::Nethogs) {
    using W = SystemMonitorWorker;
    // same thread, so these are direct calls and poll() fills m_data before returning
    QObject::connect(&m_worker, &W::cpuDataReady, [this](const CpuData& d) { m_data.cpu = d; });
    QObject::connect(&m_worker, &W::memoryDataReady, [this](const MemoryData& d) { m_data.memory = d; });
    QObject::connect(&m_worker, &W::gpuDataReady, [this](const GpuData& d) { m_data.gpu = d; });
    QObject::connect(&m_worker, &W::diskDataReady,
                     [this](const QVector<DiskPartitionData>& p, const QVector<DiskDeviceData>& d) {
                         m_data.partitions = p;
                         m_data.devices = d;
                     });
    QObject::connect(&m_worker, &W::networkDataReady,
                     [this](const QVector<NetworkInterfaceData>& d) { m_data.interfaces = d; });
    QObject::connect(&m_worker, &W::processDataReady,
                     [this](const QVector<ProcessData>& d) { m_data.processes = d; });
    QObject::connect(&m_worker, &W::systemInfoReady, [this](const SystemInfo& d) { m_data.system = d; });
    m_worker.initialize();
}

const Snapshot& Sampler::poll() {
    m_worker.poll();
    return m_data;
}

const Snapshot& Sampler::sample(int intervalMs) {
    m_worker.poll();
    QThread::msleep(intervalMs);
    return poll();
}
