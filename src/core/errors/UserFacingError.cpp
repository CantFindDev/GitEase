#include "core/errors/UserFacingError.h"

#include "core/errors/ErrorCatalog.h"

namespace gitease::core {

QString UserFacingError::title() const
{
    return ErrorCatalog::wording(id, QStringLiteral("title"), params);
}

QString UserFacingError::message() const
{
    return ErrorCatalog::wording(id, QStringLiteral("message"), params);
}

QString UserFacingError::suggestion() const
{
    return ErrorCatalog::wording(id, QStringLiteral("suggestion"), params);
}

UserFacingError blocked(const QString &id, const QVariantMap &parameters)
{
    return problem(UserFacingError::Kind::NotAllowed, id, parameters);
}

UserFacingError problem(UserFacingError::Kind kind, const QString &id,
                        const QVariantMap &parameters, const QString &details)
{
    UserFacingError error;
    error.kind = kind;
    error.id = id;
    error.params = parameters;
    error.details = details;
    // A guard rail stopped something on purpose; anything else means something actually went wrong.
    const bool onPurpose = kind == UserFacingError::Kind::NotAllowed
                        || kind == UserFacingError::Kind::IdentityMissing
                        || kind == UserFacingError::Kind::NeedsNewVersion;
    error.severity = onPurpose ? UserFacingError::Severity::Blocking
                               : UserFacingError::Severity::Error;
    return error;
}
} // namespace gitease::core
