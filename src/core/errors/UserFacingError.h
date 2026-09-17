#pragma once

#include <QMetaType>
#include <QString>

namespace gitease::core {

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
        UnexpectedOutput,
        Unknown,
    };

    Kind kind = Kind::None;
    QString title;      // short, plain language
    QString message;    // what happened
    QString suggestion; // what the user can do
    QString details;    // raw command + output, shown collapsed

    bool isError() const { return kind != Kind::None; }
};

} // namespace gitease::core

Q_DECLARE_METATYPE(gitease::core::UserFacingError)
