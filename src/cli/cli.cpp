#include "cli.h"
#include "common.h"

#include <QCoreApplication>
#include <QHash>
#include <QJsonObject>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

namespace Cli {
namespace {

struct Command {
    const char* name;
    const char* alias;
    int (*run)(const Options&);
    const char* flags; // command flags it accepts, by long name
    int maxArgs;       // -1: any
    const char* summary;
    const char* help;
};

const Command COMMANDS[] = {
    {"overview", nullptr, cmdOverview, "interval", 0, "system summary",
     "usage: archvital overview [--interval ms]"},
    {"cpu", nullptr, cmdCpu, "interval", 0, "usage, temperatures and clocks per cpu",
     "usage: archvital cpu [--interval ms]"},
    {"mem", nullptr, cmdMem, "", 0, "memory and swap",
     "usage: archvital mem"},
    {"gpu", nullptr, cmdGpu, "", 0, "gpu sensors",
     "usage: archvital gpu"},
    {"disk", nullptr, cmdDisk, "interval", 0, "filesystems and disk io",
     "usage: archvital disk [--interval ms]"},
    {"net", nullptr, cmdNet, "interval", 0, "network interfaces and rates",
     "usage: archvital net [--interval ms]"},
    {"connections", nullptr, cmdConnections, "listening filter proto", 0, "open tcp and udp sockets",
     "usage: archvital connections [-l] [-f text] [--proto tcp|udp|tcp6|udp6]\n"
     "  -l, --listening   only listening sockets\n"
     "  -f, --filter      match address, port, state, pid or process\n"
     "      --proto       tcp and udp include their ipv6 sockets\n"
     "owners of other users' sockets are only visible to root"},
    {"processes", "ps", cmdProcesses, "interval sort reverse limit filter user kernel tree", 0,
     "process list",
     "usage: archvital processes|ps [options]\n"
     "  -s, --sort      cpu (default), mem, pid, name, user, gpu\n"
     "  -r, --reverse   reverse the order\n"
     "  -n, --limit     show only the first n\n"
     "  -f, --filter    match name or pid\n"
     "  -u, --user      only this user (name or uid)\n"
     "  -k, --kernel    include kernel threads\n"
     "  -t, --tree      parent/child tree"},
    {"process", "info", cmdProcess, "interval", 1, "details about one process",
     "usage: archvital process|info <pid>\n"
     "prints the identity PID:STARTTICKS, which kill accepts to avoid hitting a reused pid"},
    {"kill", nullptr, cmdKill, "signal", -1, "send a signal to processes",
     "usage: archvital kill [-s signal] <pid[:ticks]>...\n"
     "  -s, --signal   name or number, default TERM\n"
     "exit status 3: no such process or ticks do not match, 4: not permitted"},
    {"diagnostics", "diag", cmdDiagnostics, "interval strict", 0, "health checks",
     "usage: archvital diagnostics|diag [--strict]\n"
     "exit status 1 if a check reports an error, with --strict also on warnings"},
    {"top", nullptr, cmdTop, "interval sort reverse filter user kernel delay iterations", 0,
     "live process view",
     "usage: archvital top [-d seconds] [-n frames] [-s key] [-k]\n"
     "  -d, --delay        seconds between frames, default 2\n"
     "  -n, --iterations   stop after n frames\n"
     "  -s, --sort         cpu (default), mem, pid, name, user, gpu\n"
     "  -k, --kernel       include kernel threads\n"
     "  also -r, -f text, -u user\n"
     "keys: q quit, c cpu, m memory, p pid, n name\n"
     "without a terminal one plain frame is printed; --json prints one object per frame"},
};

const Command* findCommand(const QString& name) {
    for (const Command& c : COMMANDS)
        if (name == c.name || (c.alias && name == c.alias)) return &c;
    return nullptr;
}

void printHelp() {
    print("usage: archvital [command] [options]\n");
    print("Without a command, or with 'gui', the window opens.\n\ncommands:");
    for (const Command& c : COMMANDS) {
        const QString name = c.alias ? QString("%1, %2").arg(c.name, c.alias) : QString(c.name);
        print("  " + name.leftJustified(20) + c.summary);
    }
    print("  " + QString("help [command]").leftJustified(20) + "help for a command");
    print("  " + QString("version").leftJustified(20) + "version number");
    print("\nglobal options:\n"
          "  --json                      machine readable output\n"
          "  --color auto|always|never   default auto, NO_COLOR is honoured\n"
          "  --no-color                  same as --color never\n"
          "  --interval ms               time between samples for rates, default 500\n"
          "  -h, --help\n"
          "  -V, --version\n\n"
          "exit status: 0 ok, 1 error, 2 usage, 3 no such process, 4 not permitted");
}

int usageError(const QString& message) {
    printError(message);
    std::fputs("try 'archvital --help'\n", stderr);
    return Usage;
}

// "500", "500ms" or "2s"
bool parseInterval(QString text, int& ms) {
    int factor = 1;
    if (text.endsWith("ms")) text.chop(2);
    else if (text.endsWith('s')) { text.chop(1); factor = 1000; }
    bool ok = false;
    const double v = text.toDouble(&ok) * factor;
    if (!ok || !(v >= 50 && v <= 60000)) return false;
    ms = static_cast<int>(v);
    return true;
}

bool parseCount(const QString& text, int& out) {
    bool ok = false;
    const int v = text.toInt(&ok);
    if (ok && v >= 0) out = v;
    return ok && v >= 0;
}

int run(const QStringList& args) {
    static const QHash<QString, QString> SHORT{
        {"l", "listening"}, {"f", "filter"}, {"s", "sort"}, {"r", "reverse"}, {"n", "limit"},
        {"u", "user"}, {"k", "kernel"}, {"t", "tree"}, {"d", "delay"}, {"h", "help"}, {"V", "version"}};
    static const QStringList WITH_VALUE{"color", "interval", "proto", "filter", "sort", "limit",
                                        "iterations", "user", "delay", "signal"};
    static const QStringList SWITCHES{"json", "no-color", "help", "version", "listening", "reverse",
                                      "kernel", "tree", "strict"};
    static const QStringList GLOBAL{"json", "color", "no-color", "help", "version"};

    // split into the command, its positionals and the flags
    QStringList positional;
    QVector<QPair<QString, QString>> flags; // long name, value
    bool noMoreFlags = false;
    for (int i = 0; i < args.size(); ++i) {
        const QString& a = args[i];
        if (noMoreFlags || a.size() < 2 || a[0] != '-') { positional.append(a); continue; }
        if (a == "--") { noMoreFlags = true; continue; }

        QString name, value;
        bool attached = false;
        if (a.startsWith("--")) {
            name = a.mid(2);
            const int eq = name.indexOf('=');
            if (eq >= 0) { value = name.mid(eq + 1); name.truncate(eq); attached = true; }
        } else {
            name = SHORT.value(a.mid(1, 1));
            value = a.mid(2);
            attached = a.size() > 2;
        }
        if (WITH_VALUE.contains(name)) {
            if (!attached) {
                if (i + 1 >= args.size()) return usageError("missing value for " + a);
                value = args[++i];
            }
        } else if (!SWITCHES.contains(name) || attached) {
            return usageError("unknown option: " + a);
        }
        flags.append({name, value});
    }

    Options o;
    const QString word = positional.isEmpty() ? QString() : positional.takeFirst();
    const Command* cmd = findCommand(word);
    // -s and -n mean something else for kill and top
    for (auto& [name, value] : flags) {
        if (cmd && QString(cmd->name) == "kill" && name == "sort") name = "signal";
        if (cmd && QString(cmd->name) == "top" && name == "limit") name = "iterations";
    }

    bool help = false, version = false;
    QString colorMode = "auto";
    for (const auto& [name, value] : std::as_const(flags)) {
        if (name == "help") help = true;
        else if (name == "version") version = true;
        else if (name == "json") o.json = true;
        else if (name == "no-color") colorMode = "never";
        else if (name == "color") {
            if (value != "auto" && value != "always" && value != "never")
                return usageError("--color takes auto, always or never");
            colorMode = value;
        }
    }
    const char* noColor = std::getenv("NO_COLOR");
    const char* term = std::getenv("TERM");
    o.color = colorMode == "always" ||
              (colorMode == "auto" && isatty(STDOUT_FILENO) && !(noColor && *noColor) &&
               !(term && std::strcmp(term, "dumb") == 0));

    if (help || word == "help") {
        const QString topic = word == "help" ? positional.value(0) : word;
        if (topic.isEmpty()) { printHelp(); return Ok; }
        if (const Command* c = findCommand(topic)) { print(c->help); return Ok; }
        if (topic == "gui") { print("usage: archvital [gui]\nopens the window"); return Ok; }
        if (topic == "help" || topic == "version") { print("usage: archvital " + topic); return Ok; }
        return usageError("unknown command: " + topic);
    }
    if (version || word == "version") {
        if (word == "version" && !positional.isEmpty()) return usageError("version takes no arguments");
        if (o.json) printJson("version", QJsonObject{{"version", APP_VERSION}});
        else print("archvital " APP_VERSION);
        return Ok;
    }
    // flags only, for example "archvital --json"
    if (word.isEmpty()) cmd = findCommand("overview");
    if (!cmd) return usageError("unknown command: " + word);

    o.command = cmd->name;
    o.args = positional;
    if (cmd->maxArgs >= 0 && o.args.size() > cmd->maxArgs)
        return usageError("unexpected argument: " + o.args[cmd->maxArgs]);

    const QStringList accepted = QString(cmd->flags).split(' ', Qt::SkipEmptyParts);
    for (const auto& [name, value] : std::as_const(flags)) {
        if (GLOBAL.contains(name)) continue;
        // --interval is global, commands without rates just ignore it
        if (name != "interval" && !accepted.contains(name))
            return usageError(QString("%1 does not take --%2").arg(cmd->name, name));

        if (name == "listening") o.listening = true;
        else if (name == "reverse") o.reverse = true;
        else if (name == "kernel") o.kernel = true;
        else if (name == "tree") o.tree = true;
        else if (name == "strict") o.strict = true;
        else if (name == "filter") o.filter = value;
        else if (name == "user") o.user = value;
        else if (name == "signal") o.signal = value;
        else if (name == "interval") {
            if (!parseInterval(value, o.interval)) return usageError("--interval takes 50ms to 60s");
        } else if (name == "limit") {
            if (!parseCount(value, o.limit)) return usageError("-n takes a number");
        } else if (name == "iterations") {
            if (!parseCount(value, o.iterations)) return usageError("-n takes a number");
        } else if (name == "delay") {
            bool ok = false;
            o.delay = value.toDouble(&ok);
            if (!ok || !(o.delay >= 0.1 && o.delay <= 3600)) return usageError("-d takes 0.1 to 3600 seconds");
        } else if (name == "proto") {
            if (!QStringList{"tcp", "udp", "tcp6", "udp6"}.contains(value))
                return usageError("--proto takes tcp, udp, tcp6 or udp6");
            o.proto = value;
        } else if (name == "sort") {
            if (!QStringList{"cpu", "mem", "pid", "name", "user", "gpu"}.contains(value))
                return usageError("-s takes cpu, mem, pid, name, user or gpu");
            o.sort = value;
        }
    }
    return cmd->run(o);
}

} // namespace
} // namespace Cli

bool wantsCli(int argc, char** argv) {
    if (argc < 2) return false;
    const char* a = argv[1];
    if (std::strcmp(a, "gui") == 0) return false;
    // only Qt's own options open the window, everything else is for the cli
    const char* name = a[0] == '-' && a[1] == '-' ? a + 1 : a;
    for (const char* qt : {"-platform", "-style", "-stylesheet", "-geometry", "-display", "-session"})
        if (std::strncmp(name, qt, std::strlen(qt)) == 0) return false;
    return true;
}

int runCli(int argc, char** argv) {
    // "| head" should end us quietly
    std::signal(SIGPIPE, SIG_DFL);

    QCoreApplication app(argc, argv);
    app.setApplicationName("archvital");
    app.setApplicationVersion(APP_VERSION);

    int code = Cli::run(app.arguments().mid(1));
    if (std::fflush(stdout) != 0 && code == Cli::Ok) code = Cli::Failure;
    return code;
}
