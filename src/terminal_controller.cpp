#include "terminal_controller.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QUrl>

namespace terminal {

TerminalController::TerminalController(bool demoMode, bool startDark,
                                       QString initialWorkdir, QStringList initialCommand,
                                       QObject *parent)
    : QObject(parent)
    , m_demoMode(demoMode)
    , m_startDark(startDark)
    , m_initialWorkdir(std::move(initialWorkdir))
    , m_initialCommand(std::move(initialCommand))
{
}

QString TerminalController::appVersion() const
{
    return QCoreApplication::applicationVersion();
}

bool TerminalController::openUrl(const QString &urlString)
{
    const QUrl url(urlString);
    if (!url.isValid() || url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0
        || url.host().isEmpty()) {
        return false;
    }
    return QDesktopServices::openUrl(url);
}

} // namespace terminal
