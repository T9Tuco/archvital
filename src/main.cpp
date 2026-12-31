#include <QApplication>
#include <QFont>
#include <QFontDatabase>
#include <QSettings>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "mainwindow.h"
#include "cli/cli.h"
#include "ui/stylesheet.h"
#include "core/datastructs.h"

int main(int argc, char* argv[]) {
    // command line use never creates a QApplication, so it works without a display
    if (wantsCli(argc, argv))
        return runCli(argc, argv);
    if (argc > 1 && std::strcmp(argv[1], "gui") == 0) {
        if (argc > 2 && (std::strcmp(argv[2], "-h") == 0 || std::strcmp(argv[2], "--help") == 0)) {
            std::puts("usage: archvital [gui]\nopens the window");
            return 0;
        }
        for (int i = 1; i < argc; ++i) argv[i] = argv[i + 1];
        --argc;
    }

    // without a display Qt would abort and dump core, so say it plainly instead
    const auto set = [](const char* name) { const char* v = std::getenv(name); return v && *v; };
    if (argc == 1 && !set("DISPLAY") && !set("WAYLAND_DISPLAY") && !set("QT_QPA_PLATFORM")) {
        std::fputs("archvital: no display found, try 'archvital help' for the command line\n", stderr);
        return 1;
    }

    QApplication app(argc, argv);
    app.setApplicationName("archvital");
    app.setOrganizationName("archvital");
    app.setApplicationVersion(APP_VERSION);

    // queued signals cross threads here, so Qt needs to know these types by name
    qRegisterMetaType<CpuData>("CpuData");
    qRegisterMetaType<MemoryData>("MemoryData");
    qRegisterMetaType<GpuData>("GpuData");
    qRegisterMetaType<SystemInfo>("SystemInfo");
    qRegisterMetaType<QVector<DiskPartitionData>>("QVector<DiskPartitionData>");
    qRegisterMetaType<QVector<DiskDeviceData>>("QVector<DiskDeviceData>");
    qRegisterMetaType<QVector<NetworkInterfaceData>>("QVector<NetworkInterfaceData>");
    qRegisterMetaType<QVector<ProcessData>>("QVector<ProcessData>");

    // pull the saved theme before the first window shows up
    QSettings settings("archvital", "archvital");
    Style::loadTheme(settings);

    // global app skin goes on once and then we leave it alone
    app.setStyleSheet(Style::appStyleSheet());

    app.setFont(Style::appFont());

    MainWindow w;
    w.show();

    return app.exec();
}
