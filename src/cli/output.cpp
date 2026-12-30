#include "common.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <cstdio>
#include <sys/ioctl.h>
#include <unistd.h>

namespace Cli {

QString clean(const QString& s) {
    QString out = s;
    for (QChar& c : out) {
        const char16_t u = c.unicode();
        const bool bidi = (u >= 0x202A && u <= 0x202E) || (u >= 0x2066 && u <= 0x2069);
        if (c.category() == QChar::Other_Control || u == 0x2028 || u == 0x2029 || bidi)
            c = '?';
    }
    return out;
}

void print(const QString& line) {
    const QByteArray bytes = line.toUtf8();
    std::fwrite(bytes.constData(), 1, bytes.size(), stdout);
    std::fputc('\n', stdout);
}

void printError(const QString& line) {
    std::fflush(stdout);
    std::fprintf(stderr, "archvital: %s\n", clean(line).toUtf8().constData());
}

QString paint(const Options& o, const char* sgr, const QString& text) {
    return o.color ? QString("\033[%1m%2\033[0m").arg(sgr, text) : text;
}

static bool windowSize(winsize& ws) {
    return isatty(STDOUT_FILENO) && ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0;
}

int terminalWidth() {
    winsize ws{};
    return windowSize(ws) ? ws.ws_col : 0;
}

int terminalHeight() {
    winsize ws{};
    return windowSize(ws) ? ws.ws_row : 0;
}

Table::Table(const QStringList& headers) {
    for (const QString& h : headers) {
        const bool right = h.startsWith('>');
        m_right.append(right);
        m_headers.append(right ? h.mid(1) : h);
    }
}

void Table::add(const QStringList& cells) {
    QStringList row;
    for (const QString& c : cells) row.append(clean(c));
    m_rows.append(row);
}

QStringList Table::lines(const Options& o, int width) const {
    QVector<int> widths;
    for (const QString& h : m_headers) widths.append(h.size());
    for (const auto& row : m_rows)
        for (int i = 0; i < row.size(); ++i) widths[i] = std::max(widths[i], int(row[i].size()));

    const auto format = [&](const QStringList& row) {
        QString line;
        for (int i = 0; i < row.size(); ++i) {
            if (i) line += "  ";
            if (m_right[i])                line += row[i].rightJustified(widths[i]);
            else if (i + 1 < row.size())   line += row[i].leftJustified(widths[i]);
            else                           line += row[i];
        }
        return width > 0 ? line.left(width) : line;
    };

    QStringList out{paint(o, "1", format(m_headers))};
    for (const auto& row : m_rows) out.append(format(row));
    return out;
}

void Table::print(const Options& o) const {
    for (const QString& line : lines(o, terminalWidth())) Cli::print(line);
}

void printPairs(const Options& o, const QVector<QPair<QString, QString>>& pairs) {
    int width = 0;
    for (const auto& p : pairs) width = std::max(width, int(p.first.size()));
    for (const auto& [label, value] : pairs)
        print(paint(o, "1", (label + ':').leftJustified(width + 2)) + clean(value));
}

void printJson(const QString& command, const QJsonValue& data) {
    const QJsonObject doc{{"schema", 1}, {"command", command}, {"data", data}};
    print(QString::fromUtf8(QJsonDocument(doc).toJson(QJsonDocument::Compact)));
}

} // namespace Cli
