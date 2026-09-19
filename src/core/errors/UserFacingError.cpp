#include "core/errors/UserFacingError.h"

#include "core/errors/ErrorCatalog.h"

namespace gitease::core {

QString UserFacingError::title() const
{
    return literalTitle.isEmpty() ? ErrorCatalog::wording(id, QStringLiteral("title"), params)
                                  : literalTitle;
}

QString UserFacingError::message() const
{
    return literalMessage.isEmpty() ? ErrorCatalog::wording(id, QStringLiteral("message"), params)
                                    : literalMessage;
}

QString UserFacingError::suggestion() const
{
    return literalSuggestion.isEmpty() ? ErrorCatalog::wording(id, QStringLiteral("suggestion"), params)
                                       : literalSuggestion;
}

UserFacingError literalError(UserFacingError::Kind kind, const QString &title, const QString &message,
                             const QString &suggestion, const QString &details)
{
    UserFacingError error;
    error.kind = kind;
    error.literalTitle = title;
    error.literalMessage = message;
    error.literalSuggestion = suggestion;
    error.details = details;
    return error;
}

} // namespace gitease::core
