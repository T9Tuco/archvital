#include "common.h"

#include <QJsonArray>
#include <QJsonObject>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "core/format.h"
#include "core/sampler.h"

namespace Cli {
namespace {

// terminal state lives in globals so signal handlers and atexit can restore it
termios g_saved{};
volatile sig_atomic_t g_raw = 0;
volatile sig_atomic_t g_screen = 0;
volatile sig_atomic_t g_quit = 0;    // signal that asked us to stop
volatile sig_atomic_t g_suspend = 0;
int g_wake[2] = {-1, -1};            // handlers write here so poll() returns

constexpr char ENTER_SCREEN[] = "\033[?1049h\033[?25l";
constexpr char LEAVE_SCREEN[] = "\033[?25h\033[?1049l";

// only async-signal-safe calls in here
void restoreTerminal() {
    if (g_screen) {
        g_screen = 0;
        [[maybe_unused]] const ssize_t n = ::write(STDOUT_FILENO, LEAVE_SCREEN, sizeof(LEAVE_SCREEN) - 1);
    }
    if (g_raw) {
        g_raw = 0;
        tcsetattr(STDIN_FILENO, TCSANOW, &g_saved);
    }
}

void enterTerminal() {
    if (isatty(STDIN_FILENO) && tcgetattr(STDIN_FILENO, &g_saved) == 0) {
        termios raw = g_saved;
        raw.c_lflag &= ~(ICANON | ECHO); // ISIG stays, ctrl-c must keep working
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0) g_raw = 1;
    }
    std::fputs(ENTER_SCREEN, stdout);
    g_screen = 1;
}

void onSignal(int sig) {
    const int saved = errno;
    if (sig == SIGTSTP) g_suspend = 1;
    else if (sig != SIGWINCH && sig != SIGCONT) g_quit = sig;
    [[maybe_unused]] const ssize_t n = ::write(g_wake[1], "", 1);
    errno = saved;
}

void onCrash(int sig) {
    restoreTerminal();
    ::raise(sig); // SA_RESETHAND put the default action back
}

void handle(int sig, void (*handler)(int), int flags = 0) {
    struct sigaction sa{};
    sa.sa_handler = handler;
    sa.sa_flags = flags;
    sigemptyset(&sa.sa_mask);
    sigaction(sig, &sa, nullptr);
}

long long nowMs() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}

QString bar(const Options& o, const QString& label, double percent, int cells) {
    const int filled = qBound(0, qRound(percent * cells / 100.0), cells);
    const char* color = percent >= 90 ? "31" : percent >= 75 ? "33" : "32";
    return label.leftJustified(5) + '[' + paint(o, color, QString(filled, '|')) +
           QString(cells - filled, ' ') + "] " + QString::number(percent, 'f', 1).rightJustified(5) + '%';
}

QStringList frame(const Options& o, const Snapshot& s, int width, int height) {
    const auto rows = selectProcesses(o, s.processes);
    const MemoryData& m = s.memory;
    const auto cut = [width](const QString& line) { return width > 0 ? line.left(width) : line; };

    QStringList out;
    out << cut(clean(QString("%1  up %2  load %3 %4 %5  %6 processes  sort: %7")
        .arg(s.system.hostname, Format::uptime(s.system.uptimeSeconds))
        .arg(s.system.loadAvg1, 0, 'f', 2).arg(s.system.loadAvg5, 0, 'f', 2)
        .arg(s.system.loadAvg15, 0, 'f', 2).arg(rows.size()).arg(o.sort)));
    // shorter bars in narrow terminals, so these lines never wrap
    const int cells = width > 0 ? qBound(0, width - 35, 20) : 20;
    out << bar(o, "cpu", s.cpu.overallUsage, cells) +
           (s.cpu.packageTemp > 0 ? QString("  %1 C").arg(s.cpu.packageTemp, 0, 'f', 0) : QString());
    out << bar(o, "mem", m.usagePercent, cells) +
           QString("  %1 / %2").arg(Format::bytes(m.usedKB * 1024), Format::bytes(m.totalKB * 1024));
    if (m.swapTotalKB > 0)
        out << bar(o, "swp", m.swapUsagePercent, cells) +
               QString("  %1 / %2").arg(Format::bytes(m.swapUsedKB * 1024), Format::bytes(m.swapTotalKB * 1024));
    out << QString();

    // one line is the table header
    const int room = height > 0 ? std::max(0, height - int(out.size()) - 1) : 20;
    out += processLines(o, rows.mid(0, room), width);
    if (height > 0 && out.size() > height) out.resize(height);
    return out;
}

void printFrameJson(const Options& o, const Snapshot& s) {
    QJsonArray procs;
    for (const auto& r : selectProcesses(o, s.processes)) procs.append(processJson(r.p));
    printJson("top", QJsonObject{{"system", systemJson(s.system)}, {"cpu", cpuJson(s.cpu)},
                                 {"memory", memoryJson(s.memory)}, {"processes", procs}});
}

} // namespace

int cmdTop(const Options& options) {
    using W = SystemMonitorWorker;
    Options o = options;
    const bool screen = !o.json && isatty(STDOUT_FILENO);
    // without a terminal one frame is what you want, json keeps streaming
    const int frames = o.iterations >= 0 ? o.iterations : (screen || o.json ? -1 : 1);
    if (frames == 0) return Ok;

    if (screen) {
        if (pipe2(g_wake, O_NONBLOCK | O_CLOEXEC) != 0) { printError("cannot create pipe"); return Failure; }
        for (int sig : {SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGTSTP, SIGWINCH, SIGCONT}) handle(sig, onSignal);
        for (int sig : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL}) handle(sig, onCrash, SA_RESETHAND);
        std::signal(SIGPIPE, SIG_IGN); // a failed write ends the loop instead
        std::atexit(restoreTerminal);
    }

    Sampler sampler(W::Cpu | W::Memory | W::Processes | W::System);
    const Snapshot* s = &sampler.sample(o.interval);
    if (screen) enterTerminal();

    const long long delayMs = static_cast<long long>(o.delay * 1000);
    bool watchStdin = screen && g_raw;
    bool failed = false;
    int shown = 0;
    long long next = 0;

    const auto draw = [&] {
        const QStringList lines = frame(o, *s, terminalWidth(), terminalHeight());
        const QByteArray text = "\033[H" + lines.join("\033[K\n").toUtf8() + "\033[K\033[J";
        std::fwrite(text.constData(), 1, text.size(), stdout);
        failed |= std::fflush(stdout) != 0;
    };

    while (!g_quit && !failed) {
        // one new sample per round
        if (o.json) printFrameJson(o, *s);
        else if (screen) draw();
        else {
            if (shown) print();
            for (const QString& line : frame(o, *s, 0, 0)) print(line);
        }
        if (!screen) failed |= std::fflush(stdout) != 0;
        if (++shown == frames || failed) break;

        next = nowMs() + delayMs;
        for (long long left = delayMs; left > 0 && !g_quit && !failed; left = next - nowMs()) {
            pollfd fds[2] = {{g_wake[0], POLLIN, 0}, {watchStdin ? STDIN_FILENO : -1, POLLIN, 0}};
            const int n = ::poll(fds, 2, static_cast<int>(left));
            if (n < 0 && errno != EINTR) { failed = true; break; }
            if (n <= 0) continue;

            bool redraw = false;
            if (fds[0].revents) {
                char drain[16];
                while (::read(g_wake[0], drain, sizeof(drain)) > 0) {}
                if (g_suspend) {
                    g_suspend = 0;
                    restoreTerminal();
                    std::fflush(stdout);
                    handle(SIGTSTP, SIG_DFL);
                    ::raise(SIGTSTP); // stops here until fg
                    handle(SIGTSTP, onSignal);
                    enterTerminal();
                }
                redraw = true;
            }
            if (fds[1].revents) {
                char key = 0;
                if (::read(STDIN_FILENO, &key, 1) != 1) watchStdin = false;
                else if (key == 'q') g_quit = -1;
                else if (key == 'c') { o.sort = "cpu"; redraw = true; }
                else if (key == 'm') { o.sort = "mem"; redraw = true; }
                else if (key == 'p') { o.sort = "pid"; redraw = true; }
                else if (key == 'n') { o.sort = "name"; redraw = true; }
            }
            if (redraw && screen && !g_quit) draw();
        }
        if (!g_quit && !failed) s = &sampler.poll();
    }

    if (screen) {
        restoreTerminal();
        std::fflush(stdout);
        // die from the signal we got, so the shell sees the usual status
        if (g_quit > 0) {
            handle(g_quit, SIG_DFL);
            ::raise(g_quit);
        }
    }
    return failed ? Failure : Ok;
}

} // namespace Cli
