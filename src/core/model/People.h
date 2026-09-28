#pragma once

#include <QLocale>
#include <QString>

namespace gitease::core {

// What GitEase shows for a person when there is no picture of them: the letters on their avatar
// and which of the theme's avatar colours it gets (docs/ui/07 Avatar). Pure, so the rail, the
// file table and the tests all get the same answer.
namespace People {

// Up to two capital letters from a person's name: the first letters of the first and last words,
// upper-cased the way `locale` writes capitals ("ışık özgür" gives "IÖ" in Turkish). A name with no
// letters falls back to the first letter of the email, and then to "?".
QString initials(const QString &name, const QString &email = {}, const QLocale &locale = QLocale());

// Which of `count` avatar colours a person gets. Stable for the same email, across runs and
// machines, and the same whatever letter case the email was typed in; the name is used only when
// there is no email.
int avatarIndex(const QString &email, const QString &name, int count);

} // namespace People
} // namespace gitease::core
