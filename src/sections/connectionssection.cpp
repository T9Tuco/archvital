#include "connectionssection.h"

#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QScrollBar>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QtEndian>
#include <unistd.h>
#include "ui/stylesheet.h"

namespace {
struct Owner {
    int     pid;
    QString name;
};

// socket inode -> process; only our own processes are readable without root
QHash<quint64, Owner> socketOwners() {
    QHash<quint64, Owner> owners;
    const auto pids = QDir("/proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& entry : pids) {
        bool isPid = false;
        const int pid = entry.toInt(&isPid);
        if (!isPid) continue;

        QString name;
        const QByteArray dir = "/proc/" + entry.toLatin1() + "/fd";
        const auto fds = QDir(dir).entryList(QDir::System | QDir::Files | QDir::NoDotAndDotDot);
        for (const QString& fd : fds) {
            char target[64];
            const ssize_t n = ::readlink((dir + '/' + fd.toLatin1()).constData(), target, sizeof(target) - 1);
            if (n <= 9 || qstrncmp(target, "socket:[", 8) != 0) continue;
            if (name.isEmpty()) {
                QFile comm("/proc/" + entry + "/comm");
                if (comm.open(QIODevice::ReadOnly)) name = QString::fromUtf8(comm.readAll().trimmed());
            }
            owners.insert(QByteArray(target + 8, n - 9).toULongLong(), {pid, name});
        }
    }
    return owners;
}

// "0100007F:1F90" -> "127.0.0.1:8080" (the kernel prints host-order words)
QString endpoint(const QByteArray& field) {
    const auto parts = field.split(':');
    if (parts.size() != 2) return {};
    const auto port = parts[1].toUInt(nullptr, 16);
    const QString portText = port ? QString::number(port) : "*";

    if (parts[0].size() == 8) {
        const quint32 v = qFromBigEndian<quint32>(qToLittleEndian<quint32>(parts[0].toUInt(nullptr, 16)));
        return QHostAddress(v).toString() + ':' + portText;
    }
    Q_IPV6ADDR addr{};
    for (int word = 0; word < 4; ++word)
        qToLittleEndian<quint32>(parts[0].mid(word * 8, 8).toUInt(nullptr, 16), &addr.c[word * 4]);
    return '[' + QHostAddress(addr).toString() + "]:" + portText;
}

QString tcpState(const QByteArray& hex) {
    static const char* names[] = {"", "ESTABLISHED", "SYN_SENT", "SYN_RECV", "FIN_WAIT1", "FIN_WAIT2",
                                  "TIME_WAIT", "CLOSE", "CLOSE_WAIT", "LAST_ACK", "LISTEN", "CLOSING"};
    const uint i = hex.toUInt(nullptr, 16);
    return i < std::size(names) ? names[i] : "?";
}
} // namespace

ConnectionsSection::ConnectionsSection(QWidget* parent) : QWidget(parent) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 16, 24, 16);
    outer->setSpacing(10);

    auto* head = new QHBoxLayout();
    auto* title = new QLabel(Style::heading("Connections"), this);
    title->setStyleSheet(QString("color:%1;font-size:18px;font-weight:700;").arg(Style::textPri()));
    head->addWidget(title);
    head->addStretch();
    m_count = new QLabel(this);
    m_count->setStyleSheet(QString("color:%1;font-size:12px;").arg(Style::textSec()));
    head->addWidget(m_count);
    outer->addLayout(head);

    auto* tools = new QHBoxLayout();
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText("Filter by address, port or process…");
    m_search->setMinimumWidth(280);
    m_listening = new QCheckBox("Listening only", this);
    tools->addWidget(m_search);
    tools->addWidget(m_listening);
    tools->addStretch();
    outer->addLayout(tools);

    m_table = new QTableWidget(0, 6, this);
    m_table->setHorizontalHeaderLabels({"Proto", "Local", "Remote", "State", "PID", "Process"});
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setShowGrid(false);
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(3, Qt::AscendingOrder);
    outer->addWidget(m_table, 1);

    connect(m_search, &QLineEdit::textChanged, this, [this] { applyFilter(); });
    connect(m_listening, &QCheckBox::toggled, this, [this] { applyFilter(); });

    // scanning every fd is not free, so only while the page is open
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] { if (isVisible()) refresh(); });
    timer->start(2000);
    QTimer::singleShot(0, this, &ConnectionsSection::refresh);
}

void ConnectionsSection::refresh() {
    const auto owners = socketOwners();
    const int scroll = m_table->verticalScrollBar()->value();
    m_table->setSortingEnabled(false);
    m_table->setRowCount(0);

    for (const char* proto : {"tcp", "tcp6", "udp", "udp6"}) {
        QFile f(QString("/proc/net/%1").arg(proto));
        if (!f.open(QIODevice::ReadOnly)) continue;
        const auto lines = f.readAll().split('\n');
        for (int i = 1; i < lines.size(); ++i) {
            const auto c = lines[i].simplified().split(' ');
            if (c.size() < 10) continue;
            const bool udp = proto[0] == 'u';
            const QString state = !udp ? tcpState(c[3]) : c[3] == "01" ? "ESTABLISHED" : "UNCONN";
            const auto owner = owners.constFind(c[9].toULongLong());

            const int row = m_table->rowCount();
            m_table->insertRow(row);
            const QStringList text{proto, endpoint(c[1]), endpoint(c[2]), state};
            for (int col = 0; col < text.size(); ++col)
                m_table->setItem(row, col, new QTableWidgetItem(text[col]));
            auto* pid = new QTableWidgetItem();
            if (owner != owners.constEnd()) pid->setData(Qt::DisplayRole, owner->pid);
            m_table->setItem(row, 4, pid);
            m_table->setItem(row, 5, new QTableWidgetItem(owner != owners.constEnd() ? owner->name : "—"));
        }
    }

    m_table->setSortingEnabled(true);
    applyFilter();
    m_table->verticalScrollBar()->setValue(scroll);
}

void ConnectionsSection::applyFilter() {
    const QString needle = m_search->text();
    int shown = 0;
    for (int row = 0; row < m_table->rowCount(); ++row) {
        const QString state = m_table->item(row, 3)->text();
        bool match = !m_listening->isChecked() || state == "LISTEN" || state == "UNCONN";
        if (match && !needle.isEmpty()) {
            match = false;
            for (int col = 0; col < m_table->columnCount() && !match; ++col)
                match = m_table->item(row, col)->text().contains(needle, Qt::CaseInsensitive);
        }
        m_table->setRowHidden(row, !match);
        shown += match;
    }
    m_count->setText(QString("%1 sockets").arg(shown));
}
