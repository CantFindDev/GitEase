#include "core/model/People.h"

#include <QStringList>

namespace gitease::core::People {
namespace {

// The first letter in `word`, skipping anything that isn't one (quotes, digits, brackets).
QString firstLetter(const QString &word)
{
    for (const QChar c : word) {
        if (c.isLetter())
            return QString(c);
    }
    return {};
}

} // namespace

QString initials(const QString &name, const QString &email, const QLocale &locale)
{
    const QStringList words = name.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QString letters;
    if (!words.isEmpty())
        letters += firstLetter(words.first());
    if (words.size() > 1)
        letters += firstLetter(words.last());
    if (letters.isEmpty())
        letters = firstLetter(email);
    if (letters.isEmpty())
        return QStringLiteral("?");
    // Turkish and Azerbaijani have a dotted and a dotless i with their own capitals. Qt only knows
    // that when it is built with ICU, which the Windows build is not, so it is done here.
    if (locale.language() == QLocale::Turkish || locale.language() == QLocale::Azerbaijani) {
        letters.replace(QChar(0x0069), QChar(0x0130)); // i -> İ
        letters.replace(QChar(0x0131), QChar(0x0049)); // ı -> I
    }
    return locale.toUpper(letters);
}

int avatarIndex(const QString &email, const QString &name, int count)
{
    if (count <= 0)
        return 0;
    const QString key = email.trimmed().isEmpty() ? name.trimmed() : email.trimmed().toLower();
    // FNV-1a over the UTF-16 code units: stable everywhere, unlike qHash, which is seeded per run.
    quint32 hash = 2166136261u;
    for (const QChar c : key) {
        hash ^= c.unicode();
        hash *= 16777619u;
    }
    return int(hash % quint32(count));
}

} // namespace gitease::core::People
