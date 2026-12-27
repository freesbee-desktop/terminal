// PtyProcess against real child processes: a burst of output larger than one
// read, input the child reads late, the exit code and environment, and a
// child that ignores SIGHUP when its terminal is closed.
#include "engine/pty_process.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QThread>
#include <QTimer>

#include <cerrno>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <sys/wait.h>

namespace {

int g_failures = 0;

void check(bool cond, const char *expr, int line)
{
    if (!cond) {
        std::cerr << "FAIL (line " << line << "): " << expr << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

// Runs the event loop until done() or the timeout.
void waitFor(const std::function<bool()> &done, int timeoutMs)
{
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < timeoutMs)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
}

void testLargeOutput()
{
    // 300 KB written in large blocks (cat) arrives in several reads; the
    // session must not end when one read reaches 64 KB, and "done" comes
    // after the pause.
    terminal::PtyProcess pty;
    QByteArray out;
    int code = -99;
    QObject::connect(&pty, &terminal::PtyProcess::dataReceived, [&](const QByteArray &d) { out += d; });
    QObject::connect(&pty, &terminal::PtyProcess::exited, [&](int c) { code = c; });
    CHECK(pty.start(24, 80, QString(),
                    {QStringLiteral("sh"), QStringLiteral("-c"),
                     QStringLiteral("f=$(mktemp); head -c 300000 /dev/zero | tr '\\0' x > \"$f\"; "
                                    "cat \"$f\"; rm -f \"$f\"; sleep 0.5; echo done")}));
    // Let the output pile up first, so a single read can reach the 64 KB
    // a go is cut at.
    QThread::msleep(300);
    waitFor([&] { return code != -99; }, 10000);
    CHECK(code == 0);
    CHECK(out.count('x') == 300000);
    CHECK(out.contains("done"));
}

void testLateReader()
{
    // 200 KB written before the child reads: none of it may be dropped.
    terminal::PtyProcess pty;
    QByteArray out;
    int code = -99;
    QObject::connect(&pty, &terminal::PtyProcess::dataReceived, [&](const QByteArray &d) { out += d; });
    QObject::connect(&pty, &terminal::PtyProcess::exited, [&](int c) { code = c; });
    CHECK(pty.start(24, 80, QString(),
                    {QStringLiteral("sh"), QStringLiteral("-c"),
                     QStringLiteral("stty raw -echo; sleep 0.5; head -c 204800 | wc -c | tr -d ' '")}));
    QByteArray input;
    for (int i = 0; i < 2048; ++i)
        input += QByteArray(99, 'y') + '\n';
    pty.write(input);
    waitFor([&] { return code != -99; }, 10000);
    CHECK(code == 0);
    CHECK(out.contains("204800"));
}

void testExitCodeAndEnvironment()
{
    qputenv("FREESBEE_SCREENSHOT", "/tmp/shots");
    terminal::PtyProcess pty;
    QByteArray out;
    int code = -99;
    QObject::connect(&pty, &terminal::PtyProcess::dataReceived, [&](const QByteArray &d) { out += d; });
    QObject::connect(&pty, &terminal::PtyProcess::exited, [&](int c) { code = c; });
    CHECK(pty.start(24, 80, QString(),
                    {QStringLiteral("sh"), QStringLiteral("-c"),
                     QStringLiteral("echo \"$TERM $COLORTERM ${FREESBEE_SCREENSHOT:-unset}\"; exit 3")}));
    waitFor([&] { return code != -99; }, 5000);
    CHECK(code == 3);
    CHECK(out.contains("xterm-256color truecolor unset"));
    qunsetenv("FREESBEE_SCREENSHOT");
}

void testTerminateReapsStubbornChild()
{
    // A closed tab: the child ignores SIGHUP, so it is killed after three
    // seconds, and reaped rather than left as a zombie.
    auto *pty = new terminal::PtyProcess;
    CHECK(pty->start(24, 80, QString(),
                     {QStringLiteral("sh"), QStringLiteral("-c"), QStringLiteral("trap '' HUP; sleep 100")}));
    waitFor([] { return false; }, 300);
    delete pty; // terminates
    bool reaped = false;
    waitFor([&] {
        int status = 0;
        reaped = ::waitpid(-1, &status, WNOHANG) < 0 && errno == ECHILD;
        return reaped;
    }, 6000);
    CHECK(reaped);
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    testLargeOutput();
    testLateReader();
    testExitCodeAndEnvironment();
    testTerminateReapsStubbornChild();

    if (g_failures > 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All PTY tests passed\n";
    return EXIT_SUCCESS;
}
