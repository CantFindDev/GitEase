#include "core/errors/GitErrorTranslator.h"

#include "core/errors/ErrorCatalog.h"

namespace gitease::core {
namespace {

UserFacingError fromCatalog(const char *code)
{
    const ErrorEntry *entry = ErrorCatalog::find(QString::fromLatin1(code));
    Q_ASSERT(entry);
    return entry ? ErrorCatalog::toError(*entry) : UserFacingError{};
}

UserFacingError classify(const GitResult &result)
{
    if (!result.started || result.crashed)
        return fromCatalog("GE-100");
    // git writes most problems to stderr, but a few (e.g. "nothing to commit") to stdout.
    const QString output = result.standardError + QLatin1Char('\n') + QString::fromUtf8(result.standardOutput.left(4096));
    QString host;
    if (const ErrorEntry *entry = ErrorCatalog::match(output, &host))
        return ErrorCatalog::toError(*entry, host.isEmpty() ? QVariantMap() : QVariantMap{{QStringLiteral("host"), host}});
    return fromCatalog("GE-999");
}

} // namespace

UserFacingError GitErrorTranslator::translate(const GitCommand &command, const GitResult &result)
{
    UserFacingError error = classify(result);
    error.details = formatDetails(command, result);
    if (const QStringList files = filesInTheWay(result.standardError); !files.isEmpty())
        error.params.insert(QStringLiteral("files"), files.join(QStringLiteral(", ")));
    return error;
}

QStringList GitErrorTranslator::filesInTheWay(const QString &standardError)
{
    QStringList files;
    bool listing = false;
    for (const QString &line : standardError.split(QLatin1Char('\n'))) {
        if (line.trimmed().endsWith(QLatin1Char(':')) && line.contains(QLatin1StringView("would be"))) {
            listing = true;
            continue;
        }
        if (!listing)
            continue;
        if (!line.startsWith(QLatin1Char('\t'))) {
            listing = false;
            continue;
        }
        const QString path = line.trimmed();
        if (!path.isEmpty() && !files.contains(path))
            files.append(path);
    }
    return files;
}

UserFacingError GitErrorTranslator::changedMeanwhile(UserFacingError error)
{
    if (error.id != QLatin1StringView("err_unsavedChangesInWay") || !error.params.contains(QStringLiteral("files")))
        return error;
    if (const ErrorEntry *entry = ErrorCatalog::find(QStringLiteral("GE-206"))) {
        UserFacingError changed = ErrorCatalog::toError(*entry, error.params);
        changed.details = error.details;
        return changed;
    }
    return error;
}

UserFacingError GitErrorTranslator::unexpectedOutput(const GitCommand &command, const GitResult &result)
{
    UserFacingError error = fromCatalog("GE-900");
    error.details = formatDetails(command, result);
    return error;
}

QString GitErrorTranslator::formatDetails(const GitCommand &command, const GitResult &result)
{
    QString details = QStringLiteral("$ git %1\n").arg(command.arguments.join(QLatin1Char(' ')));
    if (!command.workingDirectory.isEmpty())
        details += QStringLiteral("in: %1\n").arg(command.workingDirectory);
    if (!result.started)
        details += QStringLiteral("could not start: %1\n").arg(result.launchError);
    else if (result.crashed)
        details += QStringLiteral("git crashed\n");
    else
        details += QStringLiteral("exit code: %1\n").arg(result.exitCode);
    if (!result.standardError.isEmpty())
        details += QLatin1Char('\n') + result.standardError.trimmed() + QLatin1Char('\n');
    return details;
}

} // namespace gitease::core
