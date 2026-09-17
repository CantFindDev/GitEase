#include "core/model/VersionNames.h"

#include <QRegularExpression>

namespace gitease::core::VersionNames {

QString fromUserText(const QString &text)
{
    QString name = text.trimmed();
    static const QRegularExpression whitespace(QStringLiteral("\\s+"));
    name.replace(whitespace, QStringLiteral("-"));

    // Characters git check-ref-format rejects anywhere in a name.
    QString cleaned;
    for (const QChar c : std::as_const(name)) {
        if (c.unicode() < 0x20 || c.unicode() == 0x7f)
            continue;
        if (QStringLiteral("~^:?*[\\").contains(c))
            continue;
        cleaned.append(c);
    }
    name = cleaned;

    // Sequences Git forbids.
    while (name.contains(QStringLiteral("..")))
        name.replace(QStringLiteral(".."), QStringLiteral("."));
    name.replace(QStringLiteral("@{"), QStringLiteral("@"));
    static const QRegularExpression repeatedDashesOrSlashes(QStringLiteral("([-/])\\1+"));
    name.replace(repeatedDashesOrSlashes, QStringLiteral("\\1"));
    name.replace(QStringLiteral("/."), QStringLiteral("/"));

    // No leading or trailing punctuation, no ".lock" ending, and not the special name "@".
    static const QRegularExpression edges(QStringLiteral("^[-./]+|[./]+$"));
    for (QString previous; previous != name;) {
        previous = name;
        name.remove(edges);
        if (name.endsWith(QStringLiteral(".lock")))
            name.chop(5);
    }
    if (name == QLatin1StringView("@") || name == QLatin1StringView("HEAD"))
        return {};
    return name;
}

QString suggestionFromSubject(const QString &subject)
{
    QString base = fromUserText(subject.left(40)).toLower();
    static const QRegularExpression notWordOrDash(QStringLiteral("[^\\w-]"),
                                                  QRegularExpression::UseUnicodePropertiesOption);
    base.remove(notWordOrDash); // keep it short and simple
    return base.isEmpty() ? QStringLiteral("new-version") : QStringLiteral("from-") + base;
}

} // namespace gitease::core::VersionNames
