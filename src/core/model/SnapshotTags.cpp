#include "core/model/SnapshotTags.h"

#include <QHash>
#include <QRegularExpression>

#include <algorithm>

namespace gitease::core::SnapshotTags {

namespace {

/// GitEase's own conventions, in the order the Save box shows them.
const QList<SnapshotTag> &builtIn()
{
    static const QList<SnapshotTag> tags = [] {
        QList<SnapshotTag> list;
        for (const char *id : {"feat", "fix", "art", "docs", "style", "refactor", "perf", "test", "build", "ci", "chore", "revert"})
            list.append({QString::fromLatin1(id), QStringLiteral("color.tag.") + QString::fromLatin1(id), {}, {}});
        return list;
    }();
    return tags;
}

/// Each open project's conventions, by project root.
QHash<QString, QList<SnapshotTag>> &conventionsByRoot()
{
    static QHash<QString, QList<SnapshotTag>> tags;
    return tags;
}

/// Every project's conventions, each word once; builtIn() while no project set any.
QList<SnapshotTag> &combined()
{
    static QList<SnapshotTag> tags = builtIn();
    return tags;
}

} // namespace

const QList<SnapshotTag> &defaults()
{
    return builtIn();
}

QList<TagDefinition> defaultTags()
{
    return {{QStringLiteral("not-started"), QStringLiteral("Not started"), QStringLiteral("grey")},
            {QStringLiteral("in-progress"), QStringLiteral("In progress"), QStringLiteral("yellow")},
            {QStringLiteral("in-review"), QStringLiteral("In review"), QStringLiteral("orange")},
            {QStringLiteral("done"), QStringLiteral("Done"), QStringLiteral("green")}};
}

const QStringList &paletteKeys()
{
    static const QStringList keys{QStringLiteral("grey"),  QStringLiteral("red"),  QStringLiteral("orange"), QStringLiteral("yellow"),
                                  QStringLiteral("green"), QStringLiteral("teal"), QStringLiteral("blue"),   QStringLiteral("purple")};
    return keys;
}

bool isColor(const QString &color)
{
    static const QRegularExpression hex(QStringLiteral("^#[0-9A-Fa-f]{6}$"));
    return paletteKeys().contains(color) || hex.match(color).hasMatch();
}

const QList<SnapshotTag> &all()
{
    return combined();
}

void setProjectConventions(const QString &root, const QList<SnapshotTag> &conventions)
{
    if (conventions.isEmpty())
        conventionsByRoot().remove(root);
    else
        conventionsByRoot().insert(root, conventions);
    if (conventionsByRoot().isEmpty()) {
        combined() = builtIn();
        return;
    }
    QList<SnapshotTag> merged;
    for (const QList<SnapshotTag> &project : std::as_const(conventionsByRoot())) {
        for (const SnapshotTag &tag : project) {
            const bool taken = std::any_of(merged.cbegin(), merged.cend(), [&tag](const SnapshotTag &known) {
                return sameWord(known.id, tag.id);
            });
            if (!taken)
                merged.append(tag);
        }
    }
    combined() = merged;
}

bool sameWord(const QString &a, const QString &b)
{
    const auto plain = [](QString word) { return word.toLower().replace(QLatin1Char('_'), QLatin1Char('-')); };
    return plain(a) == plain(b);
}

const SnapshotTag *find(const QString &id)
{
    for (const QList<SnapshotTag> *list : {&all(), &builtIn()}) {
        for (const SnapshotTag &tag : *list) {
            if (sameWord(tag.id, id))
                return &tag;
        }
    }
    return nullptr;
}

TaggedTitle parse(const QString &subject)
{
    static const QRegularExpression pattern(QStringLiteral("^([A-Za-z0-9_-]+)(?:\\(([^()]*)\\))?(!)?:\\s+(.+)$"));
    const QRegularExpressionMatch match = pattern.match(subject);
    TaggedTitle parsed;
    if (!match.hasMatch() || !find(match.captured(1))) {
        parsed.title = subject;
        return parsed;
    }
    parsed.tag = find(match.captured(1))->id;
    parsed.scope = match.captured(2).trimmed();
    parsed.breaking = !match.captured(3).isEmpty();
    parsed.title = match.captured(4).trimmed();
    return parsed;
}

QString shownTitle(const QString &subject)
{
    return parse(subject).title;
}

QString compose(const TaggedTitle &title, const QString &description)
{
    const QString words = title.title.trimmed();
    if (words.isEmpty())
        return {};
    QString subject = words;
    if (find(title.tag)) {
        QString prefix = title.tag;
        const QString scope = title.scope.trimmed().remove(QLatin1Char('(')).remove(QLatin1Char(')'));
        if (!scope.isEmpty())
            prefix += QLatin1Char('(') + scope + QLatin1Char(')');
        if (title.breaking)
            prefix += QLatin1Char('!');
        subject = prefix + QStringLiteral(": ") + words;
    }

    const QString body = description.trimmed();
    QString message = subject;
    if (!body.isEmpty())
        message += QStringLiteral("\n\n") + body;
    if (title.breaking && find(title.tag))
        message += QStringLiteral("\n\nBREAKING CHANGE: ") + (body.isEmpty() ? words : body.section(QLatin1Char('\n'), 0, 0));
    return message;
}

} // namespace gitease::core::SnapshotTags
