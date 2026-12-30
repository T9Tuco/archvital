#include "connectionssection.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QScrollBar>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include "core/connections.h"
#include "ui/stylesheet.h"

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
    const auto connections = readConnections();
    const int scroll = m_table->verticalScrollBar()->value();
    // rows are rebuilt, so remember the selected socket by its endpoints
    const auto rowKey = [this](int row) {
        QString key;
        for (int col : {0, 1, 2, 4})
            key += m_table->item(row, col)->text() + '|';
        return key;
    };
    const QString selected = m_table->currentRow() >= 0 ? rowKey(m_table->currentRow()) : QString();
    m_table->setSortingEnabled(false);
    m_table->setRowCount(0);

    for (const auto& c : connections) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        const QStringList text{c.proto, c.local, c.remote, c.state};
        for (int col = 0; col < text.size(); ++col)
            m_table->setItem(row, col, new QTableWidgetItem(text[col]));
        auto* pid = new QTableWidgetItem();
        if (c.pid >= 0) pid->setData(Qt::DisplayRole, c.pid);
        m_table->setItem(row, 4, pid);
        m_table->setItem(row, 5, new QTableWidgetItem(c.pid >= 0 ? c.process : "—"));
    }

    m_table->setSortingEnabled(true);
    applyFilter();
    for (int row = 0; !selected.isEmpty() && row < m_table->rowCount(); ++row)
        if (rowKey(row) == selected) { m_table->selectRow(row); break; }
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
