#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::core {

/// What a kind of project leaves out (docs/04, Ignore templates): the files its tools make by
/// themselves, which only bloat snapshots and clash between people.
struct IgnoreTemplate {
    QString id;        ///< "unity", "unreal", "godot", "fmod", "node", "python"
    QStringList lines; ///< `.gitignore` lines, the system's own clutter (.DS_Store, Thumbs.db) included
};

/// Recognising the kind of project and suggesting what to leave out. Detection is only ever a
/// suggestion; nothing is written without the person saying yes.
namespace IgnoreTemplates {

const QList<IgnoreTemplate> &all();
const IgnoreTemplate *find(const QString &id);

/// The kinds of project the top folder's entries point to, most specific first. `folders` and
/// `files` are names in the top folder; an FMOD Studio project's ".fspro" may also come from one
/// folder down, where game projects keep theirs.
QStringList detect(const QStringList &folders, const QStringList &files);

/// The lines of `ignoreTemplate` that `gitignore` does not have yet, in template order.
QStringList missingLines(const IgnoreTemplate &ignoreTemplate, const QByteArray &gitignore);

/// The first detected kind with lines still missing from `gitignore` and not in `declined`, or empty.
QString suggestion(const QStringList &detected, const QByteArray &gitignore, const QStringList &declined);

/// The kinds of project the person said "No thanks" to, kept per computer in `localFolder`.
QStringList declined(const QString &localFolder);
/// Remembers "No thanks" for `id` in `localFolder`.
bool decline(const QString &localFolder, const QString &id);

} // namespace IgnoreTemplates

} // namespace gitease::core
