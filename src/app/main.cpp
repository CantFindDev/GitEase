#include "app/Application.h"
#include "app/AskPass.h"
#include "app/version.h"

#include "core/i18n/Localization.h"

#include <QApplication>
#include <QCommandLineParser>

int main(int argc, char *argv[])
{
    // git starts GitEase to ask for the GitHub sign-in: answer and leave, without any window.
    if (const std::optional<int> exitCode = gitease::app::runAskPassIfRequested(argc, argv))
        return *exitCode;

    QApplication qtApp(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("GitEase"));
    QApplication::setApplicationName(QStringLiteral("GitEase"));
    QApplication::setApplicationVersion(QStringLiteral(GITEASE_VERSION));

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    // The one sentence shown before any window exists; Localization reads English on
    // its own for this, since no language has been chosen yet.
    parser.addPositionalArgument(QStringLiteral("folder"),
                                 gitease::core::L(QStringLiteral("app.folderArgument")));
    parser.process(qtApp);

    gitease::app::Application app;
    app.start(parser.positionalArguments().value(0));
    return QApplication::exec();
}
