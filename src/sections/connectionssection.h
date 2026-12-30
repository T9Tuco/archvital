#pragma once

#include <QWidget>

class QCheckBox;
class QLabel;
class QLineEdit;
class QTableWidget;

// open TCP and UDP sockets and the processes that own them
class ConnectionsSection : public QWidget {
    Q_OBJECT
public:
    explicit ConnectionsSection(QWidget* parent = nullptr);

private:
    void refresh();
    void applyFilter();

    QTableWidget* m_table{nullptr};
    QLineEdit*    m_search{nullptr};
    QCheckBox*    m_listening{nullptr};
    QLabel*       m_count{nullptr};
};
