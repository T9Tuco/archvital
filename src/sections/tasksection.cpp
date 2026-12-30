#include "tasksection.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMenu>
#include <QAction>
#include <QKeyEvent>
#include <QScrollBar>
#include <QShortcut>
#include <QClipboard>
#include <QGuiApplication>
#include <QLabel>
#include <QProcess>
#include <QBrush>
#include <QColor>
#include <QSet>
#include <algorithm>
#include <signal.h>
#include "core/systemmonitor.h"
#include "ui/stylesheet.h"
#include "ui/processdialog.h"
#include "core/processidentity.h"
#include "core/format.h"

// ── ProcessTableModel ─────────────────────────────────────────────────────────

ProcessTableModel::ProcessTableModel(QObject* parent) : QAbstractTableModel(parent) {}

int ProcessTableModel::rowCount(const QModelIndex&)    const { return m_procs.size(); }
int ProcessTableModel::columnCount(const QModelIndex&) const { return Col::COUNT; }

QString ProcessTableModel::colText(const ProcessData& p, int col) {
    switch (col) {
        case PID:     return QString::number(p.pid);
        case Name:    return p.name;
        case User:    return p.user;
        case CPU:     return QString::number(p.cpuPercent, 'f', 1);
        case MemMB:   return QString::number(p.memBytes / 1024 / 1024);
        case MemPct:  return QString::number(p.memPercent, 'f', 1);
        case NetIO:
            if (p.netDownBytesPerSec < 0) return "—";
            return "↓" + Format::rate(p.netDownBytesPerSec) + " ↑" + Format::rate(p.netUpBytesPerSec);
        case GpuPct:  return p.gpuUsagePercent < 0 ? "—" : QString::number(p.gpuUsagePercent, 'f', 1);
        case Status:  return p.status;
        case Started: return p.startTime;
    }
    return {};
}

bool ProcessTableModel::rightAligned(int col) {
    return col == PID || col == CPU || col == MemMB || col == MemPct || col == NetIO || col == GpuPct;
}

QVariant ProcessTableModel::sortValue(const ProcessData& p, int col) {
    switch (col) {
        case PID:     return p.pid;
        case Name:    return p.name;
        case User:    return p.user;
        case CPU:     return p.cpuPercent;
        case MemMB:   return static_cast<qlonglong>(p.memBytes);
        case MemPct:  return p.memPercent;
        case NetIO:   return static_cast<qlonglong>(
                          std::max(p.netDownBytesPerSec, 0LL) + std::max(p.netUpBytesPerSec, 0LL));
        case GpuPct:  return p.gpuUsagePercent;
        case Status:  return p.status;
        case Started: return static_cast<qlonglong>(p.startTicks); // "hh:mm" alone wraps at midnight
    }
    return {};
}

QVariant ProcessTableModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
    switch (section) {
        case PID:     return "PID";
        case Name:    return "Name";
        case User:    return "User";
        case CPU:     return "CPU %";
        case MemMB:   return "MEM (MB)";
        case MemPct:  return "MEM %";
        case NetIO:   return "Network";
        case GpuPct:  return "GPU %";
        case Status:  return "Status";
        case Started: return "Started";
    }
    return {};
}

QVariant ProcessTableModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= m_procs.size()) return {};
    const auto& p = m_procs[index.row()];

    if (role == Qt::DisplayRole)
        return colText(p, index.column());

    if (role == Qt::ForegroundRole) {
        if (p.status == "Z")       return QBrush(Style::errorColor());
        if (p.cpuPercent > 50)     return QBrush(Style::warningColor());
    }

    if (role == Qt::TextAlignmentRole)
        return static_cast<int>((rightAligned(index.column()) ? Qt::AlignRight : Qt::AlignLeft)
                                | Qt::AlignVCenter);

    if (role == Qt::UserRole)
        return sortValue(p, index.column());

    return {};
}

// every field that is shown, sorted or filtered on
static bool differs(const ProcessData& a, const ProcessData& b) {
    return a.startTicks != b.startTicks || a.ppid != b.ppid ||
           a.name != b.name || a.user != b.user || a.status != b.status ||
           a.startTime != b.startTime || a.isKernelThread != b.isKernelThread ||
           a.cpuPercent != b.cpuPercent || a.memBytes != b.memBytes ||
           a.memPercent != b.memPercent || a.gpuUsagePercent != b.gpuUsagePercent ||
           a.netDownBytesPerSec != b.netDownBytesPerSec ||
           a.netUpBytesPerSec != b.netUpBytesPerSec;
}

void ProcessTableModel::setProcesses(const QVector<ProcessData>& newProcs) {
    QHash<int, ProcessData> newByPid;
    for (const auto& p : newProcs)
        newByPid[p.pid] = p;

    // remove rows for PIDs that disappeared
    for (int i = m_procs.size() - 1; i >= 0; --i) {
        if (!newByPid.contains(m_procs[i].pid)) {
            beginRemoveRows({}, i, i);
            m_procs.removeAt(i);
            endRemoveRows();
        }
    }

    // update existing rows, emit dataChanged only when data actually changed
    QSet<int> seen;
    for (int i = 0; i < m_procs.size(); ++i) {
        seen.insert(m_procs[i].pid);
        const auto& np = newByPid[m_procs[i].pid];
        if (differs(m_procs[i], np)) {
            m_procs[i] = np;
            emit dataChanged(index(i, 0), index(i, COUNT - 1));
        }
    }

    // append rows for new PIDs
    for (const auto& p : newProcs) {
        if (!seen.contains(p.pid)) {
            beginInsertRows({}, m_procs.size(), m_procs.size());
            m_procs.append(p);
            endInsertRows();
        }
    }
}

// ── ProcessFilterProxy ────────────────────────────────────────────────────────

ProcessFilterProxy::ProcessFilterProxy(QObject* parent)
    : QSortFilterProxyModel(parent) {
    setSortCaseSensitivity(Qt::CaseInsensitive);
}

void ProcessFilterProxy::setShowKernelThreads(bool show) {
    beginFilterChange();
    m_showKernel = show;
    endFilterChange();
}

void ProcessFilterProxy::setFilterText(const QString& text) {
    beginFilterChange();
    m_filter = text;
    endFilterChange();
}

bool ProcessFilterProxy::matches(const ProcessData& p, const QString& text, bool showKernel) {
    if (!showKernel && p.isKernelThread) return false;
    return text.isEmpty() || p.name.contains(text, Qt::CaseInsensitive) ||
           QString::number(p.pid).contains(text);
}

bool ProcessFilterProxy::filterAcceptsRow(int row, const QModelIndex&) const {
    const auto* m = static_cast<const ProcessTableModel*>(sourceModel());
    return matches(m->processAt(row), m_filter, m_showKernel);
}

// ── Tree items ────────────────────────────────────────────────────────────────

namespace {

constexpr int TicksRole = Qt::UserRole + 1;
constexpr int NameRole  = Qt::UserRole + 2;

class ProcessItem : public QTreeWidgetItem {
public:
    bool operator<(const QTreeWidgetItem& other) const override {
        const int col = treeWidget() ? treeWidget()->sortColumn() : 0;
        const QVariant a = data(col, Qt::UserRole), b = other.data(col, Qt::UserRole);
        if (a.typeId() == QMetaType::QString)
            return a.toString().compare(b.toString(), Qt::CaseInsensitive) < 0;
        return a.toDouble() < b.toDouble();
    }

    void update(const ProcessData& p) {
        for (int c = 0; c < ProcessTableModel::COUNT; ++c) {
            setText(c, ProcessTableModel::colText(p, c));
            setData(c, Qt::UserRole, ProcessTableModel::sortValue(p, c));
            setTextAlignment(c, (
                ProcessTableModel::rightAligned(c) ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
            QVariant colour;
            if (p.status == "Z")        colour = QBrush(Style::errorColor());
            else if (p.cpuPercent > 50) colour = QBrush(Style::warningColor());
            setData(c, Qt::ForegroundRole, colour);
        }
        setData(0, TicksRole, static_cast<qlonglong>(p.startTicks));
        setData(0, NameRole, p.name);
    }
};

void collectExpanded(QTreeWidgetItem* item, QVector<std::pair<QTreeWidgetItem*, bool>>& out) {
    out.append({item, item->isExpanded()});
    for (int i = 0; i < item->childCount(); ++i)
        collectExpanded(item->child(i), out);
}

// moving an item forgets what was expanded below it, so that is noted first
void detach(QTreeWidgetItem* item, QVector<std::pair<QTreeWidgetItem*, bool>>& expanded) {
    if (item->treeWidget()) collectExpanded(item, expanded);
    if (auto* parent = item->parent())
        parent->removeChild(item);
    else if (auto* tree = item->treeWidget())
        tree->takeTopLevelItem(tree->indexOfTopLevelItem(item));
}

// the name takes the spare room, but never shrinks away in a narrow window
void fitName(QHeaderView* header) {
    constexpr int minName = 160;
    const int others = header->length() - header->sectionSize(ProcessTableModel::Name);
    const auto mode = header->viewport()->width() - others > minName
                          ? QHeaderView::Stretch : QHeaderView::Interactive;
    if (mode != header->sectionResizeMode(ProcessTableModel::Name))
        header->setSectionResizeMode(ProcessTableModel::Name, mode);
    if (mode == QHeaderView::Interactive && header->sectionSize(ProcessTableModel::Name) != minName)
        header->resizeSection(ProcessTableModel::Name, minName);
}

// both views get identical columns
void setupColumns(QHeaderView* header) {
    header->setStretchLastSection(false);
    header->setDefaultSectionSize(80);
    header->resizeSection(ProcessTableModel::NetIO, 160);
    header->setSectionResizeMode(ProcessTableModel::PID,  QHeaderView::ResizeToContents);
    header->setSectionResizeMode(ProcessTableModel::Name, QHeaderView::Stretch);
    header->setSectionResizeMode(ProcessTableModel::User, QHeaderView::ResizeToContents);
    QObject::connect(header, &QHeaderView::geometriesChanged, header,
                     [header]{ fitName(header); }, Qt::QueuedConnection);
    QObject::connect(header, &QHeaderView::sectionResized, header,
                     [header](int section){ if (section != ProcessTableModel::Name) fitName(header); },
                     Qt::QueuedConnection);
}

} // namespace

// ── TaskSection ───────────────────────────────────────────────────────────────

TaskSection::TaskSection(QWidget* parent) : QWidget(parent) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    // Header
    auto* headerRow = new QHBoxLayout();
    headerRow->setContentsMargins(24, 16, 24, 10);
    headerRow->setSpacing(12);

    auto* headerLabel = new QLabel(Style::heading("Task Manager", "tasks"), this);
    headerLabel->setStyleSheet(Style::skin(
        "color:#e0e0e0;font-size:18px;font-weight:700;background:transparent;"));
    headerRow->addWidget(headerLabel);
    headerRow->addStretch();

    m_countLabel = new QLabel("", this);
    m_countLabel->setStyleSheet(Style::skin("color:#555;font-size:12px;background:transparent;"));
    headerRow->addWidget(m_countLabel);
    outer->addLayout(headerRow);

    // Toolbar
    auto* toolbar = new QHBoxLayout();
    toolbar->setContentsMargins(24, 0, 24, 10);
    toolbar->setSpacing(10);

    m_searchBox = new QLineEdit(this);
    m_searchBox->setPlaceholderText("Filter by name or PID…");
    m_searchBox->setMinimumWidth(220);
    toolbar->addWidget(m_searchBox);

    m_kernelCheck = new QCheckBox("Kernel Threads", this);
    m_kernelCheck->setChecked(false);
    toolbar->addWidget(m_kernelCheck);

    m_treeToggle = new QPushButton("Tree View", this);
    m_treeToggle->setCheckable(true);
    toolbar->addWidget(m_treeToggle);

    m_pauseButton = new QPushButton("Pause", this);
    m_pauseButton->setCheckable(true);
    m_pauseButton->setToolTip("Freeze the list (Space)");
    toolbar->addWidget(m_pauseButton);

    toolbar->addStretch();
    outer->addLayout(toolbar);

    // Separator
    auto* sep = new QWidget(this);
    sep->setFixedHeight(1);
    sep->setStyleSheet(Style::skin("background:#2a2a2a;"));
    outer->addWidget(sep);

    // View stack
    m_viewStack = new QStackedWidget(this);
    outer->addWidget(m_viewStack, 1);

    // Flat table view
    m_model = new ProcessTableModel(this);
    m_proxy = new ProcessFilterProxy(this);
    m_proxy->setSourceModel(m_model);
    m_proxy->setSortRole(Qt::UserRole);

    m_tableView = new QTableView(this);
    m_tableView->setModel(m_proxy);
    m_tableView->setSortingEnabled(true);
    m_tableView->sortByColumn(ProcessTableModel::CPU, Qt::DescendingOrder);
    setupColumns(m_tableView->horizontalHeader());
    m_tableView->verticalHeader()->setVisible(false);
    m_tableView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tableView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tableView->setAlternatingRowColors(true);
    m_tableView->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tableView->setShowGrid(false);
    m_tableView->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tableView->setTabKeyNavigation(false);
    m_viewStack->addWidget(m_tableView);

    // Tree view
    m_treeView = new QTreeWidget(this);
    m_treeView->setColumnCount(ProcessTableModel::COUNT);
    m_treeView->setHeaderLabels({"PID","Name","User","CPU %","MEM (MB)","MEM %",
                                  "Network","GPU %","Status","Started"});
    m_treeView->setContextMenuPolicy(Qt::CustomContextMenu);
    m_treeView->setAlternatingRowColors(true);
    m_treeView->setUniformRowHeights(true);
    m_treeView->setExpandsOnDoubleClick(false);
    m_treeView->sortByColumn(ProcessTableModel::PID, Qt::AscendingOrder);
    m_treeView->setSortingEnabled(true);
    setupColumns(m_treeView->header());
    m_viewStack->addWidget(m_treeView);

    // filter debounce — avoids re-filtering on every keystroke with many processes
    m_filterTimer = new QTimer(this);
    m_filterTimer->setSingleShot(true);
    m_filterTimer->setInterval(150);

    // Connections
    connect(m_searchBox, &QLineEdit::textChanged, this, [this]{ m_filterTimer->start(); });
    connect(m_filterTimer, &QTimer::timeout, this, &TaskSection::applyFilter);
    connect(m_kernelCheck, &QCheckBox::toggled, this, &TaskSection::applyFilter);
    connect(m_treeToggle, &QPushButton::toggled, this, [this](bool checked){
        const Picked picked = selected();
        m_treeMode = checked;
        m_viewStack->setCurrentIndex(checked ? 1 : 0);
        if (checked) syncTree();
        select(picked);
    });
    connect(m_pauseButton, &QPushButton::toggled, this, [this](bool paused){
        if (!paused) applyProcesses();
        updateCount();
    });

    for (QAbstractItemView* view : {static_cast<QAbstractItemView*>(m_tableView),
                                    static_cast<QAbstractItemView*>(m_treeView)}) {
        connect(view, &QWidget::customContextMenuRequested, this, &TaskSection::showContextMenu);
        connect(view, &QAbstractItemView::doubleClicked, this, [this]{ openDetails(selected()); });
        view->installEventFilter(this);
    }
    m_searchBox->installEventFilter(this);

    for (const QKeySequence& keys : {QKeySequence(Qt::CTRL | Qt::Key_F), QKeySequence(Qt::Key_Slash)}) {
        // only fires while this page is the visible one
        auto* shortcut = new QShortcut(keys, this);
        connect(shortcut, &QShortcut::activated, this, [this]{
            m_searchBox->setFocus(Qt::ShortcutFocusReason);
            m_searchBox->selectAll();
        });
    }

    auto& mon = SystemMonitor::instance();
    connect(&mon, &SystemMonitor::processDataUpdated,
            this, &TaskSection::onProcessesUpdated);
}

void TaskSection::onProcessesUpdated(QVector<ProcessData> procs) {
    m_latestProcs = procs;
    if (!m_pauseButton->isChecked()) applyProcesses();
    updateCount();
}

void TaskSection::updateCount() {
    m_countLabel->setText(QString("%1 processes%2")
        .arg(m_shownProcs.size())
        .arg(m_pauseButton->isChecked() ? " · paused" : ""));
}

QAbstractItemView* TaskSection::currentView() const {
    if (m_treeMode) return m_treeView;
    return m_tableView;
}

TaskSection::Picked TaskSection::selected() const {
    if (m_treeMode) {
        const auto items = m_treeView->selectedItems();
        if (items.isEmpty()) return {};
        const auto* item = items.first();
        return {item->data(0, Qt::UserRole).toInt(), item->data(0, TicksRole).toLongLong(),
                item->data(0, NameRole).toString()};
    }
    const auto rows = m_tableView->selectionModel()->selectedRows();
    if (rows.isEmpty()) return {};
    const auto& p = m_model->processAt(m_proxy->mapToSource(rows.first()).row());
    return {p.pid, p.startTicks, p.name};
}

void TaskSection::select(const Picked& picked) {
    auto* selection = currentView()->selectionModel();
    QModelIndex index;
    if (m_treeMode) {
        auto* item = m_items.value(picked.pid);
        if (item && item->data(0, TicksRole).toLongLong() == picked.startTicks)
            index = m_treeView->indexFromItem(item);
    } else {
        for (int row = 0; row < m_model->rowCount(); ++row) {
            const auto& p = m_model->processAt(row);
            if (p.pid != picked.pid || p.startTicks != picked.startTicks) continue;
            index = m_proxy->mapFromSource(m_model->index(row, 0));
            break;
        }
    }
    if (index.isValid())
        selection->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    else
        selection->clearSelection();
}

template <typename Change> void TaskSection::keepSelection(Change change) {
    const Picked picked = selected();
    auto* view = currentView();
    const int scroll = view->verticalScrollBar()->value();
    change();
    // Qt selects a neighbour when the selected row goes away, Del must never hit that one
    if (selected().pid != picked.pid || selected().startTicks != picked.startTicks)
        select(picked);
    view->verticalScrollBar()->setValue(scroll);
}

void TaskSection::applyProcesses() {
    keepSelection([this]{
        m_shownProcs = m_latestProcs;
        m_model->setProcesses(m_shownProcs);
        if (m_treeMode) syncTree();
    });
}

void TaskSection::applyFilter() {
    keepSelection([this]{
        m_proxy->setShowKernelThreads(m_kernelCheck->isChecked());
        m_proxy->setFilterText(m_searchBox->text());
        if (m_treeMode) syncTree();
    });
}

// updates the tree in place so expansion, selection and scroll position survive
void TaskSection::syncTree() {
    const bool    showKernel = m_kernelCheck->isChecked();
    const QString filter     = m_searchBox->text();

    QHash<int, const ProcessData*> wanted;
    for (const auto& p : std::as_const(m_shownProcs))
        if (ProcessFilterProxy::matches(p, filter, showKernel)) wanted.insert(p.pid, &p);

    const int scroll = m_treeView->verticalScrollBar()->value();
    QTreeWidgetItem* current = m_treeView->currentItem();
    QVector<std::pair<QTreeWidgetItem*, bool>> expanded;
    QVector<QTreeWidgetItem*> added;

    m_treeView->setUpdatesEnabled(false);
    m_treeView->setSortingEnabled(false); // sort once at the end, not per cell

    // drop exited processes and recycled PIDs, their children are placed again below
    const auto known = m_items.keys();
    for (int pid : known) {
        auto* item = m_items.value(pid);
        const ProcessData* p = wanted.value(pid);
        if (p && item->data(0, TicksRole).toLongLong() == p->startTicks) continue;
        while (item->childCount()) {
            auto* child = item->child(0);
            detach(child, expanded);
            m_treeView->addTopLevelItem(child);
        }
        if (item == current) current = nullptr;
        expanded.removeIf([item](const auto& entry){ return entry.first == item; });
        detach(item, expanded);
        expanded.removeIf([item](const auto& entry){ return entry.first == item; });
        m_items.remove(pid);
        delete item;
    }

    for (const ProcessData* p : std::as_const(wanted)) {
        auto*& item = m_items[p->pid];
        if (!item) {
            item = new ProcessItem;
            added.append(item);
        }
        static_cast<ProcessItem*>(item)->update(*p);
    }

    for (const ProcessData* p : std::as_const(wanted)) {
        auto* item   = m_items.value(p->pid);
        auto* parent = p->ppid != p->pid ? m_items.value(p->ppid) : nullptr;
        for (auto* up = parent; up; up = up->parent())
            if (up == item) { parent = nullptr; break; } // never build a loop
        const bool placed = item->parent() || item->treeWidget();
        if (placed && item->parent() == parent) continue;
        detach(item, expanded);
        if (parent) parent->addChild(item);
        else        m_treeView->addTopLevelItem(item);
    }

    // new processes start open down to the second level
    for (auto* item : std::as_const(added))
        item->setExpanded(!item->parent() || !item->parent()->parent());
    // reverse order, so the oldest note of an item wins
    for (auto it = expanded.crbegin(); it != expanded.crend(); ++it)
        it->first->setExpanded(it->second);

    m_treeView->setSortingEnabled(true);
    if (current)
        m_treeView->selectionModel()->setCurrentIndex(
            m_treeView->indexFromItem(current), QItemSelectionModel::NoUpdate);
    m_treeView->setUpdatesEnabled(true);
    m_treeView->verticalScrollBar()->setValue(scroll);
}

void TaskSection::openDetails(const Picked& picked) {
    if (picked.pid < 0) return;
    (new ProcessDialog(picked.pid, this, QByteArray::number(picked.startTicks)))->show();
}

void TaskSection::focusList() {
    auto* view = currentView();
    view->setFocus(Qt::OtherFocusReason);
    if (selected().pid >= 0) return;
    const QModelIndex first = view->model()->index(0, 0);
    if (first.isValid())
        view->selectionModel()->setCurrentIndex(
            first, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
}

bool TaskSection::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::Resize) {
        if (watched == m_tableView) fitName(m_tableView->horizontalHeader());
        if (watched == m_treeView)  fitName(m_treeView->header());
    }
    if (event->type() != QEvent::KeyPress)
        return QWidget::eventFilter(watched, event);
    const auto* key = static_cast<QKeyEvent*>(event);

    if (key->key() == Qt::Key_Escape) {
        m_searchBox->clear();
        m_filterTimer->stop();
        applyFilter();
        if (watched == m_searchBox) focusList();
        return true;
    }
    if (watched == m_searchBox) {
        if (key->key() != Qt::Key_Down) return false;
        if (m_filterTimer->isActive()) { m_filterTimer->stop(); applyFilter(); }
        focusList();
        return true;
    }

    const Picked picked = selected();
    switch (key->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            openDetails(picked);
            return true;
        case Qt::Key_Delete:
            if (picked.pid >= 0 && !key->isAutoRepeat())
                ProcessActions::send(this, picked.pid, QByteArray::number(picked.startTicks), picked.name,
                                     key->modifiers() & Qt::ShiftModifier ? SIGKILL : SIGTERM);
            return true;
        case Qt::Key_Space:
            if (!key->isAutoRepeat()) m_pauseButton->toggle();
            return true;
        default:
            return QWidget::eventFilter(watched, event);
    }
}

void TaskSection::showContextMenu(const QPoint& pos) {
    auto* view = currentView();
    const QModelIndex index = view->indexAt(pos);
    if (!index.isValid()) return;
    view->selectionModel()->setCurrentIndex(
        index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    // taken from the row the user sees, the PID may be reused while the menu is open
    const Picked picked = selected();
    if (picked.pid < 0) return;
    const int pid = picked.pid;
    const QByteArray ticks = QByteArray::number(picked.startTicks);

    QMenu menu(this);
    menu.addAction(QString("PID: %1 — %2").arg(pid).arg(QString(picked.name).replace('&', "&&")))
        ->setEnabled(false);
    menu.addSeparator();
    connect(menu.addAction("Details…"), &QAction::triggered, this, [this, picked]{ openDetails(picked); });
    ProcessActions::addToMenu(&menu, this, pid, ticks, picked.name);
    menu.addSeparator();
    connect(menu.addAction("Copy PID"), &QAction::triggered, this, [pid]{
        QGuiApplication::clipboard()->setText(QString::number(pid));
    });
    connect(menu.addAction("Open /proc folder"), &QAction::triggered, this, [pid]{
        QProcess::startDetached("xdg-open", {QString("/proc/%1").arg(pid)});
    });

    menu.exec(view->viewport()->mapToGlobal(pos));
}
