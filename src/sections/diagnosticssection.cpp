#include "diagnosticssection.h"

#include <QScrollArea>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QFrame>
#include <QProcess>
#include <QDateTime>
#include <QGuiApplication>
#include <QClipboard>
#include <QTextEdit>
#include "core/systemmonitor.h"
#include "ui/stylesheet.h"
#include "ui/toastmanager.h"

DiagnosticsSection::DiagnosticsSection(QWidget* parent) : QWidget(parent) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    // Header row
    auto* hdrRow = new QHBoxLayout();
    hdrRow->setContentsMargins(24, 16, 24, 10);
    hdrRow->setSpacing(12);

    auto* hdrLabel = new QLabel(Style::heading("Diagnostics"), this);
    hdrLabel->setStyleSheet(Style::skin(
        "color:#e0e0e0;font-size:18px;font-weight:700;background:transparent;"));
    hdrRow->addWidget(hdrLabel);
    hdrRow->addStretch();

    m_runBtn = new QPushButton("▶  Run Diagnostics", this);
    m_runBtn->setObjectName("accentBtn");
    hdrRow->addWidget(m_runBtn);

    m_copyBtn = new QPushButton("⎘  Copy Report", this);
    hdrRow->addWidget(m_copyBtn);
    m_copyBtn->setEnabled(false);

    outer->addLayout(hdrRow);

    auto* sep = new QWidget(this);
    sep->setFixedHeight(1);
    sep->setStyleSheet(Style::skin("background:#2a2a2a;"));
    outer->addWidget(sep);

    m_timestampLabel = new QLabel("Not yet run", this);
    m_timestampLabel->setStyleSheet(Style::skin(
        "color:#555;font-size:12px;padding:8px 24px 0;background:transparent;"));
    outer->addWidget(m_timestampLabel);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    outer->addWidget(scroll);

    auto* inner = new QWidget();
    inner->setStyleSheet(Style::skin("background:transparent;"));
    scroll->setWidget(inner);

    m_findingsLayout = new QVBoxLayout(inner);
    m_findingsLayout->setContentsMargins(24, 16, 24, 24);
    m_findingsLayout->setSpacing(10);

    m_findingsContainer = inner;
    m_findingsLayout->addStretch();

    // Connections
    connect(m_runBtn,  &QPushButton::clicked, this, &DiagnosticsSection::runDiagnostics);
    connect(m_copyBtn, &QPushButton::clicked, this, [this]{
        QGuiApplication::clipboard()->setText(m_reportText);
        ToastManager::instance().success("Report copied to clipboard");
    });

    auto& mon = SystemMonitor::instance();
    connect(&mon, &SystemMonitor::diskDataUpdated,
            this, &DiagnosticsSection::onDiskUpdated);
    connect(&mon, &SystemMonitor::cpuDataUpdated,
            this, &DiagnosticsSection::onCpuUpdated);
    connect(&mon, &SystemMonitor::processDataUpdated,
            this, &DiagnosticsSection::onProcessesUpdated);

    // auto-run once per process, a theme change rebuilds this page
    static bool autoRan = false;
    if (!autoRan)
        QTimer::singleShot(3000, this, [this]{ autoRan = true; runDiagnostics(); });
}

void DiagnosticsSection::onDiskUpdated(QVector<DiskPartitionData> p, QVector<DiskDeviceData>) {
    m_diskParts = std::move(p);
}
void DiagnosticsSection::onCpuUpdated(CpuData d) { m_cpuData = std::move(d); }
void DiagnosticsSection::onProcessesUpdated(QVector<ProcessData> p) { m_procs = std::move(p); }

void DiagnosticsSection::clearFindings() {
    while (QLayoutItem* item = m_findingsLayout->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }
    m_findingsLayout->addStretch();
}

void DiagnosticsSection::addFinding(const DiagnosticFinding& f) {
    // Remove the stretch first
    if (m_findingsLayout->count() > 0) {
        QLayoutItem* last = m_findingsLayout->itemAt(m_findingsLayout->count() - 1);
        if (last && last->spacerItem()) {
            m_findingsLayout->removeItem(last);
            delete last;
        }
    }

    auto* card = new QWidget(m_findingsContainer);
    const QString borderColor =
        f.severity == DiagnosticFinding::Severity::Error   ? Style::error() :
        f.severity == DiagnosticFinding::Severity::Warning ? Style::warning() :
        f.severity == DiagnosticFinding::Severity::Info    ? Style::info() :
                                                              "#2a2a2a";
    card->setObjectName("card");
    card->setStyleSheet(Style::skin(QString(
        "background:#1a1a1a;border:1px solid %1;border-radius:10px;").arg(borderColor)));

    auto* cl = new QVBoxLayout(card);
    cl->setContentsMargins(14, 12, 14, 12);
    cl->setSpacing(6);

    // Title row
    auto* titleRow = new QHBoxLayout();
    const QString icon =
        f.severity == DiagnosticFinding::Severity::Error   ? "✗" :
        f.severity == DiagnosticFinding::Severity::Warning ? "⚠" :
        f.severity == DiagnosticFinding::Severity::Info    ? "ℹ" : "✓";
    const QString color =
        f.severity == DiagnosticFinding::Severity::Error   ? Style::error() :
        f.severity == DiagnosticFinding::Severity::Warning ? Style::warning() :
        f.severity == DiagnosticFinding::Severity::Info    ? Style::info() :
                                                              Style::accent();
    auto* iconLbl = new QLabel(icon, card);
    iconLbl->setStyleSheet(Style::skin(
        QString("color:%1;font-size:16px;font-weight:bold;background:transparent;")
            .arg(color)));
    titleRow->addWidget(iconLbl);

    auto* titleLbl = new QLabel(f.title, card);
    titleLbl->setStyleSheet(Style::skin(
        QString("color:%1;font-size:13px;font-weight:600;background:transparent;")
            .arg(color)));
    titleRow->addWidget(titleLbl);
    titleRow->addStretch();
    cl->addLayout(titleRow);

    if (!f.details.isEmpty()) {
        auto* detLbl = new QLabel(f.details, card);
        detLbl->setStyleSheet(Style::skin(
            "color:#9e9e9e;font-size:12px;background:transparent;padding-left:24px;"));
        detLbl->setWordWrap(true);
        cl->addWidget(detLbl);
    }

    m_findingsLayout->addWidget(card);
    m_findingsLayout->addStretch();
}

void DiagnosticsSection::runDiagnostics() {
    if (m_pendingAsyncChecks > 0) return; // a run is already in flight, don't stack another

    clearFindings();
    m_reportText.clear();
    m_copyBtn->setEnabled(false);
    m_runBtn->setEnabled(false);
    m_runTimestamp = QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss");
    m_timestampLabel->setText("Running…");

    m_pendingAsyncChecks = 2;

    // both are async, the ui thread must not block on them
    runCheck(Diagnostics::systemdCommand(), &Diagnostics::systemdFinding, &m_systemdFinding);
    runCheck(Diagnostics::journalCommand(), &Diagnostics::journalFinding, &m_journalFinding);
}

void DiagnosticsSection::runCheck(const Diagnostics::Command& command,
                                  DiagnosticFinding (*evaluate)(bool, const QString&),
                                  DiagnosticFinding* result) {
    auto* proc = new QProcess(this);
    const auto done = [this, proc, evaluate, result](bool ok) {
        *result = evaluate(ok, QString::fromLocal8Bit(proc->readAllStandardOutput()));
        proc->deleteLater();
        if (--m_pendingAsyncChecks == 0) finishDiagnostics();
    };
    connect(proc, &QProcess::finished, this, [done](int code, QProcess::ExitStatus status) {
        done(status == QProcess::NormalExit && code == 0);
    });
    connect(proc, &QProcess::errorOccurred, this, [done](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart) done(false); // crashed etc still emits finished()
    });
    proc->start(command.program, command.args);
}

void DiagnosticsSection::finishDiagnostics() {
    m_timestampLabel->setText("Last run: " + m_runTimestamp);
    m_reportText += "Archvital Diagnostics Report\n";
    m_reportText += "Generated: " + m_runTimestamp + "\n";
    m_reportText += QString(40, '=') + "\n\n";

    QVector<DiagnosticFinding> findings{m_systemdFinding, m_journalFinding};
    findings += Diagnostics::localFindings(m_cpuData, m_diskParts, m_procs);

    // ── Display findings ──────────────────────────────────────────────────
    for (const auto& f : findings) {
        addFinding(f);
        const QString sevStr =
            f.severity == DiagnosticFinding::Severity::Error   ? "[ERROR]  " :
            f.severity == DiagnosticFinding::Severity::Warning ? "[WARN]   " :
            f.severity == DiagnosticFinding::Severity::Info    ? "[INFO]   " : "[OK]     ";
        m_reportText += sevStr + f.title + "\n";
        if (!f.details.isEmpty())
            m_reportText += "         " + f.details + "\n";
        m_reportText += "\n";
    }

    m_copyBtn->setEnabled(true);
    m_runBtn->setEnabled(true);

    // Toast for critical findings
    int errors = 0, warnings = 0;
    for (const auto& f : findings) {
        if (f.severity == DiagnosticFinding::Severity::Error)   errors++;
        if (f.severity == DiagnosticFinding::Severity::Warning) warnings++;
    }
    if (errors > 0)
        ToastManager::instance().error(
            QString("%1 critical diagnostic issue(s) found").arg(errors));
    else if (warnings > 0)
        ToastManager::instance().warning(
            QString("%1 warning(s) found in diagnostics").arg(warnings));
    else
        ToastManager::instance().success("Diagnostics: All checks passed");
}
