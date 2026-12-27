#pragma once

#include <QByteArray>
#include <QObject>
#include <QSocketNotifier>
#include <QString>
#include <QStringList>

#include <sys/types.h>

namespace terminal {

// Spawns a child shell/command inside a POSIX pseudo-terminal (forkpty) and
// streams output asynchronously via QSocketNotifier. Input the child is not
// reading yet waits in a queue; an exited or terminated child is reaped in
// the background, so none is left as a zombie.
class PtyProcess final : public QObject {
    Q_OBJECT

public:
    explicit PtyProcess(QObject *parent = nullptr);
    ~PtyProcess() override;

    bool start(int rows, int cols,
               const QString &workingDirectory = QString(),
               const QStringList &command = {});
    void write(const QByteArray &data);
    void resize(int rows, int cols);
    void terminate();

    bool isRunning() const { return m_childPid > 0 && m_masterFd >= 0; }

signals:
    void dataReceived(const QByteArray &data);
    // Once the child is gone: its exit status, 128 + the signal that ended
    // it, or -1 when it did not exit within a moment of closing the terminal.
    void exited(int exitCode);

private slots:
    void onReadyRead();
    void onReadyWrite();

private:
    void flushPending();
    void cleanup();

    int m_masterFd = -1;
    pid_t m_childPid = -1;
    QSocketNotifier *m_notifier = nullptr;
    QSocketNotifier *m_writeNotifier = nullptr;
    QByteArray m_pending; // input the PTY could not take yet
};

} // namespace terminal
