#pragma once

#include <QByteArray>
#include <QObject>
#include <QSocketNotifier>
#include <QString>
#include <QStringList>

#include <sys/types.h>

namespace terminal {

// Spawns a child shell/command inside a POSIX pseudo-terminal (forkpty) and
// streams output asynchronously via QSocketNotifier.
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
    void exited(int exitCode);

private slots:
    void onReadyRead();

private:
    void cleanup();

    int m_masterFd = -1;
    pid_t m_childPid = -1;
    QSocketNotifier *m_notifier = nullptr;
};

} // namespace terminal
