#pragma once

#include <QString>

// text formatting shared by the gui and the cli
namespace Format {

// -1 means the rate is not available
inline QString rate(long long bytesPerSec) {
    if (bytesPerSec < 0) return "—";
    if (bytesPerSec < 1024) return QString("%1 B/s").arg(bytesPerSec);
    if (bytesPerSec < 1024 * 1024) return QString::number(bytesPerSec / 1024.0, 'f', 1) + " KB/s";
    return QString::number(bytesPerSec / 1024.0 / 1024.0, 'f', 1) + " MB/s";
}

inline QString bytes(long long b) {
    static const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB"};
    double v = static_cast<double>(b);
    int u = 0;
    while (v >= 1024.0 && u < 5) { v /= 1024.0; ++u; }
    return QString::number(v, 'f', u ? 1 : 0) + ' ' + units[u];
}

inline QString uptime(long long sec) {
    const long long d = sec / 86400, h = sec % 86400 / 3600, m = sec % 3600 / 60;
    if (d > 0) return QString("%1d %2h %3m").arg(d).arg(h).arg(m);
    if (h > 0) return QString("%1h %2m").arg(h).arg(m);
    return QString("%1m").arg(m);
}

} // namespace Format
