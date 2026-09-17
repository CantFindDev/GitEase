#include "app/Application.h"
#include "app/version.h"

#include <QApplication>
#include <QCommandLineParser>

int main(int argc, char *argv[])
{
    QApplication qtApp(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("GitEase"));
    QApplication::setApplicationName(QStringLiteral("GitEase"));
    QApplication::setApplicationVersion(QStringLiteral(GITEASE_VERSION));

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("folder"), QStringLiteral("Project folder to open."));
    parser.process(qtApp);

    gitease::app::Application app;
    app.start(parser.positionalArguments().value(0));
    return QApplication::exec();
}
