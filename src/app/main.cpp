#include "app/Application.h"
#include "app/AskPass.h"
#include "app/version.h"

#include "core/i18n/Localization.h"
#include "core/log/Log.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>

int main(int argc, char *argv[])
{
    // git starts GitEase to ask for the GitHub sign-in: answer and leave, without any window.
    if (const std::optional<int> exitCode = gitease::app::runAskPassIfRequested(argc, argv))
        return *exitCode;

    QApplication qtApp(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("GitEase"));
    QApplication::setApplicationName(QStringLiteral("GitEase"));
    QApplication::setApplicationVersion(QStringLiteral(GITEASE_VERSION));
#ifdef GITEASE_APP_ICON
    QApplication::setWindowIcon(QIcon(QStringLiteral(GITEASE_APP_ICON)));
#endif

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption debugOption(QStringLiteral("debug"),
                                         gitease::core::L(QStringLiteral("app.debugOption")));
    const QCommandLineOption levelOption(QStringLiteral("log-level"),
                                         gitease::core::L(QStringLiteral("app.logLevelOption")),
                                         QStringLiteral("level"));
    parser.addOption(debugOption);
    parser.addOption(levelOption);
    // The one sentence shown before any window exists; Localization reads English on
    // its own for this, since no language has been chosen yet.
    parser.addPositionalArgument(QStringLiteral("folder"),
                                 gitease::core::L(QStringLiteral("app.folderArgument")));
    parser.process(qtApp);

    // The log starts before anything else, so a problem while starting up is written down too.
    gitease::core::Log::start();
    gitease::core::Log::setLevel(parser.isSet(debugOption) ? QtDebugMsg : QtInfoMsg);
    if (parser.isSet(levelOption)) {
        QtMsgType chosen = QtInfoMsg;
        if (gitease::core::Log::levelFromName(parser.value(levelOption), &chosen))
            gitease::core::Log::setLevel(chosen);
        else
            qWarning().noquote() << gitease::core::L(QStringLiteral("app.unknownLogLevel"),
                                            {{QStringLiteral("value"), parser.value(levelOption)}});
    }
    qCInfo(gitease::core::logUi).noquote() << QStringLiteral("GitEase %1 starting; log: %2")
                                         .arg(QStringLiteral(GITEASE_VERSION), gitease::core::Log::currentFile());

    gitease::app::Application app;
    app.start(parser.positionalArguments().value(0));
    const int code = QApplication::exec();
    gitease::core::Log::stop();
    return code;
}
