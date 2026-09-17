#pragma once

#include <QString>

namespace gitease::core {

// The name and email recorded with each snapshot (git user.name / user.email).
struct Identity {
    QString name;
    QString email;

    bool isComplete() const { return !name.trimmed().isEmpty() && !email.trimmed().isEmpty(); }
};

} // namespace gitease::core
