#pragma once

#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QVector>
#include "core/datastructs.h"

namespace Cli {

enum Exit { Ok = 0, Failure = 1, Usage = 2, NoProcess = 3, Denied = 4 };

struct Options {
    QString     command;
    QStringList args;            // positionals after the command
    bool        json{false};
    bool        color{false};    // already resolved from --color, NO_COLOR and the tty
    int         interval{500};   // ms between the two samples for rates
    bool        listening{false};
    bool        reverse{false};
    bool        kernel{false};
    bool        tree{false};
    bool        strict{false};
    int         limit{-1};       // processes -n
    int         iterations{-1};  // top -n
    double      delay{2.0};      // top -d, seconds
    QString     filter;
    QString     proto;
    QString     user;
    QString     sort{"cpu"};
    QString     signal{"TERM"};
};

// ── output ────────────────────────────────────────────────────────────────────

// drops control and bidi characters, process names must not steer the terminal
QString clean(const QString& s);
void print(const QString& line = {});
void printError(const QString& line);
QString paint(const Options& o, const char* sgr, const QString& text);
int terminalWidth();   // 0 when stdout is not a terminal
int terminalHeight();

class Table {
public:
    // a header starting with '>' is right aligned
    explicit Table(const QStringList& headers);
    void add(const QStringList& cells);
    // lines including the header, cut to width if width > 0
    QStringList lines(const Options& o, int width) const;
    void print(const Options& o) const;

private:
    QStringList          m_headers;
    QVector<bool>        m_right;
    QVector<QStringList> m_rows;
};

// label: value pairs, labels padded to a common width
void printPairs(const Options& o, const QVector<QPair<QString, QString>>& pairs);

// {"schema":1,"command":..,"data":..} on one line
void printJson(const QString& command, const QJsonValue& data);

// a negative reading means "not available" and becomes null
inline QJsonValue orNull(double v) { return v < 0 ? QJsonValue() : QJsonValue(v); }
inline QJsonValue orNull(long long v) { return v < 0 ? QJsonValue() : QJsonValue(static_cast<qint64>(v)); }

// ── processes, shared by the list and top ─────────────────────────────────────

struct Row {
    ProcessData p;
    int depth{0};
};
// applies -k, -f, -u, -s, -r and -t
QVector<Row> selectProcesses(const Options& o, const QVector<ProcessData>& all);
QStringList processLines(const Options& o, const QVector<Row>& rows, int width);
QJsonValue processJson(const ProcessData& p);

// ── commands ──────────────────────────────────────────────────────────────────

int cmdOverview(const Options& o);
int cmdCpu(const Options& o);
int cmdMem(const Options& o);
int cmdGpu(const Options& o);
int cmdDisk(const Options& o);
int cmdNet(const Options& o);
int cmdConnections(const Options& o);
int cmdProcesses(const Options& o);
int cmdProcess(const Options& o);
int cmdKill(const Options& o);
int cmdDiagnostics(const Options& o);
int cmdTop(const Options& o);

// JSON views of the sampled data
QJsonValue systemJson(const SystemInfo& s);
QJsonValue cpuJson(const CpuData& c);
QJsonValue memoryJson(const MemoryData& m);

} // namespace Cli
