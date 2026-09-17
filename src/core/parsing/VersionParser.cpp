#include "core/parsing/VersionParser.h"

#include <QString>

namespace gitease::core {
namespace {

QVersionNumber parseAfterPrefix(const QByteArray &output, QLatin1StringView prefix)
{
    const QString text = QString::fromUtf8(output).trimmed();
    if (!text.startsWith(prefix))
        return {};
    return QVersionNumber::fromString(QStringView(text).mid(prefix.size()));
}

} // namespace

QVersionNumber parseGitVersion(const QByteArray &output)
{
    return parseAfterPrefix(output, QLatin1StringView("git version "));
}

QVersionNumber parseLfsVersion(const QByteArray &output)
{
    return parseAfterPrefix(output, QLatin1StringView("git-lfs/"));
}

} // namespace gitease::core
