#include "engine/pty_process.h"

#include <QDir>

#include <cerrno>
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

#include <vector>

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

    int masterFd = -1;
    const pid_t pid = forkpty(&masterFd, nullptr, nullptr, &ws);
    if (pid < 0)
        return false;

    if (pid == 0) {
        // Child process: clean environment, move to working directory, exec directly.
        setenv("TERM", "xterm-256color", 1);
        setenv("COLORTERM", "truecolor", 1);
        unsetenv("FREESBEE_SCREENSHOT");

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

    const char *ptr = data.constData();
    qsizetype remaining = data.size();
    while (remaining > 0) {
        const ssize_t written = ::write(m_masterFd, ptr, static_cast<size_t>(remaining));
        if (written > 0) {
            ptr += written;
            remaining -= written;
        } else if (written < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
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
        ::kill(pid, SIGHUP);
        int status = 0;
        ::waitpid(pid, &status, WNOHANG);
    }
}

void PtyProcess::onReadyRead()
{
    if (m_masterFd < 0)
        return;

    char buf[8192];
    QByteArray chunk;
    for (;;) {
        const ssize_t n = ::read(m_masterFd, buf, sizeof(buf));
        if (n > 0) {
            chunk.append(buf, static_cast<qsizetype>(n));
            if (chunk.size() >= 65536)
                break;
        } else if (n == 0) {
            break;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                if (!chunk.isEmpty())
                    emit dataReceived(chunk);
                return;
            }
            if (errno == EINTR)
                continue;
            break;
        }
    }

    if (!chunk.isEmpty())
        emit dataReceived(chunk);

    // EOF or EIO on PTY master means the slave side closed (shell exited).
    int exitCode = 0;
    if (m_childPid > 0) {
        int status = 0;
        if (::waitpid(m_childPid, &status, WNOHANG) > 0 && WIFEXITED(status))
            exitCode = WEXITSTATUS(status);
    }
    cleanup();
    emit exited(exitCode);
}

void PtyProcess::cleanup()
{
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
