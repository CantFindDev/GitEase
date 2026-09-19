#pragma once

#include <QMetaType>
#include <QString>
#include <QVariantMap>

namespace gitease::core {

// A problem in the person's own words. The sentences are not stored here: the error carries an
// `id` and the values its sentences need, and the wording is read from the language files when it
// is shown (docs/09). That is what lets one id serve every hosting service and every language.
struct UserFacingError {
    enum class Kind {
        None,
        GitNotRunnable,
        NotARepository,
        UntrustedFolder,
        FileInUse,
        PathTooLong,
        RepositoryBusy,
        NetworkUnavailable,
        SignInFailed,
        IdentityMissing,   // snapshots need a name and email first
        NotAllowed,        // a guard rail blocked the action; message explains why
        NeedsNewVersion,   // saving while visiting an old snapshot: start a new version first
        PushRejected,      // someone uploaded first: get their changes, then publish again
        NoPermission,      // signed in, but not allowed to do this online
        RemoteNotFound,    // the online project doesn't exist (or is private and not visible)
        Conflicts,         // the same files were changed in two places
        GitProblem,        // a known problem from the error catalog without special handling
        UnexpectedOutput,
        Unknown,
    };

    // How the problem is shown, which is not the same question as what it is.
    enum class Severity {
        Info,
        Warning,  // an expected part of the work, like two people changing one file
        Error,    // something actually went wrong
        Blocking, // GitEase stopped this on purpose; nothing is broken
    };

    Kind kind = Kind::None;
    QString id;         // e.g. "err_fileTooBig"; the wording files are keyed by this
    QString code;       // the searchable code shown to the person, e.g. "GE-411"; may be empty
    Severity severity = Severity::Error;
    QVariantMap params; // values for the {placeholders} in this error's sentences
    QString details;    // the command and git's raw answer, shown collapsed; never translated

    // Set instead of `id` while a message still lives in C++ rather than in a wording file.
    // Temporary: every guard rail is being moved to an id, and these go once the last one has.
    QString literalTitle;
    QString literalMessage;
    QString literalSuggestion;

    bool isError() const { return kind != Kind::None; }

    // The sentences, resolved when asked for: the active host's override if it has one, then the
    // chosen language, then English. Empty when neither an id nor a literal was set.
    QString title() const;
    QString message() const;
    QString suggestion() const;
};

// Builds an error whose sentences are still written in C++ rather than in a wording file.
// Temporary, and goes away with the literal* fields above.
UserFacingError literalError(UserFacingError::Kind kind, const QString &title, const QString &message,
                             const QString &suggestion = {}, const QString &details = {});

} // namespace gitease::core

Q_DECLARE_METATYPE(gitease::core::UserFacingError)
