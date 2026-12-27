#include "engine/pty_process.h"

#include <QCoreApplication>
#include <QDir>
#include <QPointer>
#include <QTimer>

#include <cerrno>
#include <algorithm>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <pwd.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#if defined(__FreeBSD__)
#include <libutil.h>
#elif defined(__APPLE__)
#include <util.h>
#else
#include <pty.h>
#endif

#include <functional>
#include <memory>
#include <vector>

extern char **environ;

namespace terminal {

namespace {

QString resolveUserShell()
{
    if (const char *envShell = std::getenv("SHELL"); envShell && envShell[0] != '\0')
        return QString::fromLocal8Bit(envShell);

    if (struct passwd *pw = getpwuid(getuid()); pw && pw->pw_shell && pw->pw_shell[0] != '\0')
        return QString::fromLocal8Bit(pw->pw_shell);

    return QStringLiteral("/bin/sh");
}

// The child's environment, made before fork: after it, in a process with
// threads (Qt has several), only async-signal-safe calls are safe, and
// setenv may allocate. The strings live in storage until exec.
std::vector<char *> childEnvironment(QList<QByteArray> &storage)
{
    static const QByteArrayList dropped = {"TERM=", "COLORTERM=", "FREESBEE_SCREENSHOT="};
    for (char **e = environ; e && *e; ++e) {
        const QByteArray entry(*e);
        if (std::none_of(dropped.cbegin(), dropped.cend(),
                         [&](const QByteArray &d) { return entry.startsWith(d); }))
            storage.append(entry);
    }
    storage.append("TERM=xterm-256color");
    storage.append("COLORTERM=truecolor");
    std::vector<char *> env;
    env.reserve(static_cast<size_t>(storage.size()) + 1);
    for (QByteArray &entry : storage)
        env.push_back(entry.data());
    env.push_back(nullptr);
    return env;
}

int exitCodeOf(int status)
{
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    if (WIFSIGNALED(status))
        return 128 + WTERMSIG(status);
    return -1;
}

// Reaps pid without blocking the interface: checks every 50 ms, from a timer
// owned by the application, so it goes on after the PtyProcess is deleted
// (a closed tab). done(exitCode) runs once: when the child is reaped, or with
// -1 after reportAfterMs if it is still there. killAfterMs > 0 sends SIGKILL
// to a child still running then (one that ignored SIGHUP).
void reapLater(pid_t pid, int reportAfterMs, int killAfterMs, std::function<void(int)> done)
{
    auto *timer = new QTimer(QCoreApplication::instance());
    auto waited = std::make_shared<int>(0);
    auto pending = std::make_shared<std::function<void(int)>>(std::move(done));
    const auto report = [pending](int code) {
        if (*pending) {
            const auto callback = std::move(*pending);
            *pending = nullptr;
            callback(code);
        }
    };
    timer->setInterval(50);
    QObject::connect(timer, &QTimer::timeout, timer, [=] {
        int status = 0;
        const pid_t r = ::waitpid(pid, &status, WNOHANG);
        if (r == pid || (r < 0 && errno != EINTR)) {
            timer->stop();
            timer->deleteLater();
            report(r == pid ? exitCodeOf(status) : -1);
            return;
        }
        *waited += 50;
        if (*waited >= reportAfterMs)
            report(-1);
        if (killAfterMs > 0 && *waited == killAfterMs)
            ::kill(pid, SIGKILL);
    });
    timer->start();
}

} // namespace

PtyProcess::PtyProcess(QObject *parent)
    : QObject(parent)
{
}

PtyProcess::~PtyProcess()
{
    terminate();
}

bool PtyProcess::start(int rows, int cols,
                       const QString &workingDirectory,
                       const QStringList &command)
{
    if (isRunning())
        return false;

    struct winsize ws{};
    ws.ws_row = static_cast<unsigned short>(std::max(1, rows));
    ws.ws_col = static_cast<unsigned short>(std::max(1, cols));

    const QString program = command.isEmpty() ? resolveUserShell() : command.first();
    QList<QByteArray> argStorage;
    if (command.isEmpty()) {
        argStorage.append(program.toLocal8Bit());
    } else {
        for (const QString &arg : command)
            argStorage.append(arg.toLocal8Bit());
    }

    std::vector<char *> argv;
    argv.reserve(static_cast<size_t>(argStorage.size()) + 1);
    for (QByteArray &a : argStorage)
        argv.push_back(a.data());
    argv.push_back(nullptr);

    const QByteArray workDirBytes = workingDirectory.isEmpty()
        ? QDir::homePath().toLocal8Bit()
        : workingDirectory.toLocal8Bit();

    QList<QByteArray> envStorage;
    std::vector<char *> envp = childEnvironment(envStorage);

    int masterFd = -1;
    const pid_t pid = forkpty(&masterFd, nullptr, nullptr, &ws);
    if (pid < 0)
        return false;

    if (pid == 0) {
        // Child process: only async-signal-safe calls until exec. The
        // environment was made before fork (childEnvironment).
        environ = envp.data();

        if (!workDirBytes.isEmpty()) {
            if (chdir(workDirBytes.constData()) != 0) {
                // Fall back to current directory if target cannot be entered.
            }
        }

        // Reset signal mask and default handlers inherited from the GUI parent.
        sigset_t emptySet;
        sigemptyset(&emptySet);
        sigprocmask(SIG_SETMASK, &emptySet, nullptr);
        signal(SIGINT, SIG_DFL);
        signal(SIGQUIT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        signal(SIGHUP, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);

        // Close any non-CLOEXEC file descriptors inherited from the GUI parent.
#if defined(__FreeBSD__)
        closefrom(3);
#else
        const long maxFd = sysconf(_SC_OPEN_MAX);
        const int upper = (maxFd > 3 && maxFd <= 65536) ? static_cast<int>(maxFd) : 4096;
        for (int fd = 3; fd < upper; ++fd)
            ::close(fd);
#endif

        execvp(argv[0], argv.data());
        _exit(127);
    }

    // Parent process: mark master fd close-on-exec and non-blocking.
    const int fdFlags = fcntl(masterFd, F_GETFD);
    if (fdFlags >= 0)
        fcntl(masterFd, F_SETFD, fdFlags | FD_CLOEXEC);

    const int flFlags = fcntl(masterFd, F_GETFL);
    if (flFlags >= 0)
        fcntl(masterFd, F_SETFL, flFlags | O_NONBLOCK);

    m_masterFd = masterFd;
    m_childPid = pid;

    m_notifier = new QSocketNotifier(m_masterFd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &PtyProcess::onReadyRead);
    return true;
}

void PtyProcess::write(const QByteArray &data)
{
    if (m_masterFd < 0 || data.isEmpty())
        return;
    // In order: after what is still waiting.
    m_pending.append(data);
    if (!m_writeNotifier || !m_writeNotifier->isEnabled())
        flushPending();
}

// Writes what the PTY takes now; the rest waits for it to be writable again
// (a big paste, or a program that is not reading its input yet).
void PtyProcess::flushPending()
{
    qsizetype done = 0;
    while (done < m_pending.size()) {
        const ssize_t written = ::write(m_masterFd, m_pending.constData() + done,
                                        static_cast<size_t>(m_pending.size() - done));
        if (written > 0) {
            done += written;
        } else if (written < 0 && errno == EINTR) {
            continue;
        } else if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            break;
        } else {
            m_pending.clear(); // the PTY is gone: onReadyRead ends the session
            done = 0;
            break;
        }
    }
    m_pending.remove(0, done);

    if (m_pending.isEmpty()) {
        if (m_writeNotifier)
            m_writeNotifier->setEnabled(false);
        return;
    }
    if (!m_writeNotifier) {
        m_writeNotifier = new QSocketNotifier(m_masterFd, QSocketNotifier::Write, this);
        connect(m_writeNotifier, &QSocketNotifier::activated, this, &PtyProcess::onReadyWrite);
    }
    m_writeNotifier->setEnabled(true);
}

void PtyProcess::onReadyWrite()
{
    if (m_masterFd >= 0)
        flushPending();
}

void PtyProcess::resize(int rows, int cols)
{
    if (m_masterFd < 0)
        return;

    struct winsize ws{};
    ws.ws_row = static_cast<unsigned short>(std::max(1, rows));
    ws.ws_col = static_cast<unsigned short>(std::max(1, cols));
    ioctl(m_masterFd, TIOCSWINSZ, &ws);
}

void PtyProcess::terminate()
{
    const pid_t pid = m_childPid;
    cleanup();
    if (pid > 0) {
        // Closing the PTY hangs up the session too; a child still there after
        // three seconds is killed. Either way it is reaped, not left a zombie.
        ::kill(pid, SIGHUP);
        reapLater(pid, 3000, 3000, nullptr);
    }
}

void PtyProcess::onReadyRead()
{
    if (m_masterFd < 0)
        return;

    char buf[8192];
    QByteArray chunk;
    bool closed = false;
    for (;;) {
        const ssize_t n = ::read(m_masterFd, buf, sizeof(buf));
        if (n > 0) {
            chunk.append(buf, static_cast<qsizetype>(n));
            // Enough for one go: hand it over and let the event loop run (the
            // notifier fires again for the rest). Not the end of the session.
            if (chunk.size() >= 65536)
                break;
        } else if (n == 0) {
            closed = true;
            break;
        } else if (errno == EINTR) {
            continue;
        } else {
            // EAGAIN: nothing more for now. EIO (or another error): the
            // slave side closed, the shell exited.
            closed = errno != EAGAIN && errno != EWOULDBLOCK;
            break;
        }
    }

    if (!chunk.isEmpty())
        emit dataReceived(chunk);
    if (!closed)
        return;

    // The exit status comes once the child is reaped, which can be a moment
    // after the PTY closed. One that lingers without its terminal for half a
    // minute is killed, so the reaping ends.
    const pid_t pid = m_childPid;
    cleanup();
    if (pid <= 0) {
        emit exited(-1);
        return;
    }
    QPointer<PtyProcess> self(this);
    reapLater(pid, 2000, 30000, [self](int code) {
        if (self)
            emit self->exited(code);
    });
}

void PtyProcess::cleanup()
{
    if (m_writeNotifier) {
        m_writeNotifier->setEnabled(false);
        m_writeNotifier->deleteLater();
        m_writeNotifier = nullptr;
    }
    m_pending.clear();
    if (m_notifier) {
        m_notifier->setEnabled(false);
        m_notifier->deleteLater();
        m_notifier = nullptr;
    }
    if (m_masterFd >= 0) {
        ::close(m_masterFd);
        m_masterFd = -1;
    }
    m_childPid = -1;
}

} // namespace terminal
