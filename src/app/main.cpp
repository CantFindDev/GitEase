#include "app/Application.h"
#include "app/version.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication qtApp(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("GitEase"));
    QApplication::setApplicationName(QStringLiteral("GitEase"));
    QApplication::setApplicationVersion(QStringLiteral(GITEASE_VERSION));

    gitease::app::Application app;
    app.start();
    return QApplication::exec();
}
