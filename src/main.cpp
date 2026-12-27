#include "terminal_controller.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QStandardPaths>
#include <QTranslator>

#include <freesbee/application.h>

namespace {

void installTerminalTranslation(QCoreApplication &app)
{
    auto *translator = new QTranslator(&app);
    const QLocale locale = QLocale::system();

    QStringList dirs;
#ifdef TERMINAL_BUILD_TRANSLATIONS
    dirs.append(QStringLiteral(TERMINAL_BUILD_TRANSLATIONS));
#endif
#ifdef TERMINAL_INSTALL_TRANSLATIONS
    dirs.append(QStringLiteral(TERMINAL_INSTALL_TRANSLATIONS));
#endif
    dirs.append(QStandardPaths::locateAll(
        QStandardPaths::GenericDataLocation,
        QStringLiteral("freesbee-terminal/translations"),
        QStandardPaths::LocateDirectory));

    for (const QString &dir : dirs) {
        if (translator->load(locale, QStringLiteral("freesbee-terminal"), QStringLiteral("_"), dir)) {
            app.installTranslator(translator);
            return;
        }
    }
    delete translator;
}

} // namespace

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("freesbee-terminal"));
    app.setApplicationDisplayName(QCoreApplication::translate("main", "Terminal"));
    app.setApplicationVersion(QStringLiteral(TERMINAL_VERSION));
    app.setOrganizationDomain(QStringLiteral("freesbee.dev"));
    app.setDesktopFileName(QStringLiteral("freesbee-terminal"));
    app.setWindowIcon(QIcon(QStringLiteral(":/qt/qml/Freesbee/Terminal/assets/icons/freesbee-terminal.svg")));
    installTerminalTranslation(app);

    QCommandLineParser cli;
    cli.setApplicationDescription(
        QCoreApplication::translate("main", "Command-line terminal for Freesbee."));
    cli.addHelpOption();
    cli.addVersionOption();

    const QCommandLineOption workdirOption(
        {QStringLiteral("w"), QStringLiteral("workdir")},
        QCoreApplication::translate("main", "Start the shell in the given directory."),
        QStringLiteral("dir"));
    const QCommandLineOption execOption(
        {QStringLiteral("e"), QStringLiteral("command")},
        QCoreApplication::translate("main", "Run a command instead of the default shell."),
        QStringLiteral("cmd"));
    const QCommandLineOption demoOption(
        QStringLiteral("demo"),
        QCoreApplication::translate("main", "Display sample offline terminal output."));
    const QCommandLineOption darkOption(
        QStringLiteral("dark"),
        QCoreApplication::translate("main", "Start in dark mode."));

    cli.addOption(workdirOption);
    cli.addOption(execOption);
    cli.addOption(demoOption);
    cli.addOption(darkOption);
    cli.process(app);

    QStringList initialCmd;
    if (cli.isSet(execOption)) {
        initialCmd.append(cli.value(execOption));
        initialCmd.append(cli.positionalArguments());
    }

    terminal::TerminalController controller(
        cli.isSet(demoOption),
        cli.isSet(darkOption),
        cli.value(workdirOption),
        initialCmd);

    QQmlApplicationEngine engine;
    Freesbee::prepareEngine(engine);
    engine.setInitialProperties({
        {QStringLiteral("controller"), QVariant::fromValue(&controller)},
    });

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("Freesbee.Terminal", "Main");

    return app.exec();
}
