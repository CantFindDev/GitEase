#pragma once

#include <QList>
#include <QString>

namespace gitease::core {

/// One convention a save's title can start with (docs/01, Commit flags): the Conventional Commit
/// word written into the title ("fix: …") and shown as it is written.
struct SnapshotTag {
    QString id;         ///< "feat", "fix", "art", …: the word itself
    QString colorToken; ///< GitEase's own colour for its default words ("color.tag.feat"); empty otherwise
    QString name;       ///< unused since conventions show their word; kept for old config files
    QString color;      ///< a chosen colour: a palette key ("red") or "#RRGGBB"; empty uses colorToken

    bool operator==(const SnapshotTag &) const = default;
};

/// A tag a snapshot can carry, like "In review": a label of its own, never part of the title, that
/// can be changed after saving. Several can be on one snapshot.
struct TagDefinition {
    QString id;    ///< stable across renames: what snapshots store
    QString name;  ///< what people see
    QString color; ///< a palette key ("orange") or "#RRGGBB"

    bool operator==(const TagDefinition &) const = default;
};

/// A snapshot title split into its tag and the words after it. A title without a known tag has an
/// empty `tag` and is left whole in `title`.
struct TaggedTitle {
    QString tag;
    QString scope;         ///< the part of the project, from "feat(ui): …"; often empty
    bool breaking = false; ///< "feat!: …": a change others have to adapt to
    QString title;

    bool operator==(const TaggedTitle &) const = default;
};

/// Reading and writing tagged snapshot titles. Pure: no git, no widgets.
namespace SnapshotTags {

/// GitEase's own conventions, the list a person starts with.
const QList<SnapshotTag> &defaults();
/// The tags a person starts with: Not started, In progress, In review and Done.
QList<TagDefinition> defaultTags();
/// The names of the colours a tag or convention can take besides a "#RRGGBB" of its own, in the
/// order the colour menus list them; each is the theme token "color.palette.<name>".
const QStringList &paletteKeys();
/// Whether `color` is a palette key or "#RRGGBB".
bool isColor(const QString &color);

/// The conventions offered in the Save box: every open project's list, each word once, or the
/// defaults when no project set one.
const QList<SnapshotTag> &all();
/// Sets the conventions of the project at `root`; an empty list forgets the project.
void setProjectConventions(const QString &root, const QList<SnapshotTag> &conventions);
/// The convention with `id` among all(), then among defaults(); null when neither has it.
const SnapshotTag *find(const QString &id);
/// Whether two convention words are the same one: capitals don't count, and a dash and an
/// underscore are one mark ("BREAKING_CHANGE" is "breaking-change").
bool sameWord(const QString &a, const QString &b);

/// `subject` split into tag, scope, breaking mark and title; only known tags are recognised.
TaggedTitle parse(const QString &subject);
/// The words a list shows for `subject`: the title without its tag.
QString shownTitle(const QString &subject);

/// The whole message for a save: "feat(ui)!: title", a blank line and `description`, and for a
/// breaking change a "BREAKING CHANGE:" footer (with the description, or the title when there is none).
QString compose(const TaggedTitle &title, const QString &description);

} // namespace SnapshotTags

} // namespace gitease::core
