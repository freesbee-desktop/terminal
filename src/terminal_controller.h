#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <qqmlregistration.h>

namespace terminal {

class TerminalController final : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(TerminalController)
    QML_UNCREATABLE("Provided by the application")

    Q_PROPERTY(QString appVersion READ appVersion CONSTANT)
    Q_PROPERTY(bool demoMode READ demoMode CONSTANT)
    Q_PROPERTY(bool startDark READ startDark CONSTANT)
    Q_PROPERTY(QString initialWorkdir READ initialWorkdir CONSTANT)
    Q_PROPERTY(QStringList initialCommand READ initialCommand CONSTANT)

public:
    TerminalController(bool demoMode, bool startDark,
                       QString initialWorkdir, QStringList initialCommand,
                       QObject *parent = nullptr);

    QString appVersion() const;
    bool demoMode() const { return m_demoMode; }
    bool startDark() const { return m_startDark; }
    QString initialWorkdir() const { return m_initialWorkdir; }
    QStringList initialCommand() const { return m_initialCommand; }

    Q_INVOKABLE bool openUrl(const QString &urlString);

private:
    bool m_demoMode = false;
    bool m_startDark = false;
    QString m_initialWorkdir;
    QStringList m_initialCommand;
};

} // namespace terminal
