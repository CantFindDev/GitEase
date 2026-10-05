#include "core/process/GitIdentity.h"

namespace gitease::core {
namespace {

QString &activeName()
{
    static QString name;
    return name;
}

QString &activeEmail()
{
    static QString email;
    return email;
}

} // namespace

void GitIdentity::set(const QString &name, const QString &email)
{
    activeName() = name.trimmed();
    activeEmail() = email.trimmed();
}

QString GitIdentity::name()
{
    return activeName();
}

QString GitIdentity::email()
{
    return activeEmail();
}

QMap<QString, QString> GitIdentity::environment()
{
    if (activeName().isEmpty() || activeEmail().isEmpty())
        return {};
    return {{QStringLiteral("GIT_CONFIG_COUNT"), QStringLiteral("2")},
            {QStringLiteral("GIT_CONFIG_KEY_0"), QStringLiteral("user.name")},
            {QStringLiteral("GIT_CONFIG_VALUE_0"), activeName()},
            {QStringLiteral("GIT_CONFIG_KEY_1"), QStringLiteral("user.email")},
            {QStringLiteral("GIT_CONFIG_VALUE_1"), activeEmail()}};
}

} // namespace gitease::core
