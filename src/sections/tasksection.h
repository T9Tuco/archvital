#pragma once

#include <QWidget>
#include <QTableView>
#include <QTreeWidget>
#include <QLineEdit>
#include <QCheckBox>
#include <QPushButton>
#include <QStackedWidget>
#include <QAbstractTableModel>
#include <QSortFilterProxyModel>
#include <QLabel>
#include <QTimer>
#include <QHash>
#include "core/datastructs.h"

class ProcessTableModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Col { PID=0, Name, User, CPU, MemMB, MemPct, NetIO, GpuPct, Status, Started, COUNT };

    explicit ProcessTableModel(QObject* parent = nullptr);
    int      rowCount(const QModelIndex& = {})    const override;
    int      columnCount(const QModelIndex& = {}) const override;
    QVariant data(const QModelIndex&, int role = Qt::DisplayRole) const override;
    QVariant headerData(int, Qt::Orientation, int role = Qt::DisplayRole) const override;
    void     setProcesses(const QVector<ProcessData>& procs);
    const ProcessData& processAt(int row) const { return m_procs[row]; }

    static QString  colText(const ProcessData& p, int col);
    static QVariant sortValue(const ProcessData& p, int col);
    static bool     rightAligned(int col);

private:
    QVector<ProcessData> m_procs;
};

class ProcessFilterProxy : public QSortFilterProxyModel {
    Q_OBJECT
public:
    explicit ProcessFilterProxy(QObject* parent = nullptr);
    void setShowKernelThreads(bool show);
    void setFilterText(const QString& text);
    // shared by the table and the tree, matches name and PID only
    static bool matches(const ProcessData& p, const QString& text, bool showKernel);

protected:
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override;

private:
    bool    m_showKernel{false};
    QString m_filter;
};

class TaskSection : public QWidget {
    Q_OBJECT
public:
    explicit TaskSection(QWidget* parent = nullptr);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void onProcessesUpdated(QVector<ProcessData> procs);
    void showContextMenu(const QPoint& pos);

private:
    // what the user picked; start ticks tell a recycled PID apart
    struct Picked {
        int       pid{-1};
        long long startTicks{0};
        QString   name;
    };

    Picked selected() const;
    void   select(const Picked& picked);
    // runs a data or filter change without letting the selection jump to a neighbour
    template <typename Change> void keepSelection(Change change);
    void   applyProcesses();
    void   applyFilter();
    void   syncTree();
    void   openDetails(const Picked& picked);
    void   updateCount();
    void   focusList();
    QAbstractItemView* currentView() const;

    ProcessTableModel*   m_model{nullptr};
    ProcessFilterProxy*  m_proxy{nullptr};
    QTableView*          m_tableView{nullptr};
    QTreeWidget*         m_treeView{nullptr};
    QStackedWidget*      m_viewStack{nullptr};
    QLineEdit*           m_searchBox{nullptr};
    QCheckBox*           m_kernelCheck{nullptr};
    QPushButton*         m_treeToggle{nullptr};
    QPushButton*         m_pauseButton{nullptr};
    QLabel*              m_countLabel{nullptr};
    QTimer*              m_filterTimer{nullptr};
    bool                 m_treeMode{false};
    QVector<ProcessData> m_latestProcs;
    QVector<ProcessData> m_shownProcs;   // frozen while paused
    QHash<int, QTreeWidgetItem*> m_items;
};
