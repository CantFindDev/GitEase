#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::core {

/// How much a "Leave out" choice covers, from the one file outwards (docs/04).
enum class IgnoreScope { File, Type, Folder, TopFolder };

/// One way to leave a file or folder out: the `.gitignore` line and the name the menu shows.
struct IgnoreChoice {
    IgnoreScope scope = IgnoreScope::File;
    QString line;  ///< exactly what is written, e.g. "/Assets/Art/" or "*.psd"
    QString label; ///< the file, ending or folder name the wording puts in {name}
};

/// What leaving out one line would touch right now.
struct IgnorePreview {
    QStringList saved; ///< files kept in snapshots that the line matches; they stay kept unless asked
    int newFiles = 0;  ///< files not in any snapshot yet that would drop out of Changed files
};

/// One rule of a `.gitignore` file, as the Project settings list shows it.
struct IgnoreRule {
    int line = 0;          ///< 1-based line number in the file
    QString pattern;       ///< the line as written, without surrounding spaces
    bool byGitEase = false; ///< it sits in GitEase's own section
    bool exception = false; ///< it starts with '!': it brings back what an earlier line left out
};

/// Which rule of which list leaves one file or folder out, from `git check-ignore -v`.
struct LeftOutMatch {
    QString path;     ///< repo-relative; a folder ends with '/'
    QString listPath; ///< the list holding the rule: a repo-relative .gitignore, or a file outside the project
    int line = 0;     ///< 1-based line number of the rule in that list
    QString pattern;  ///< the rule as written
};

/// Reading and writing the "# Added by GitEase" section of `.gitignore`. Pure: no git, no files.
class IgnoreList {
public:
    /// The heading GitEase's own lines sit under; lines elsewhere in the file are never touched.
    static QString sectionHeader() { return QStringLiteral("# Added by GitEase"); }

    /// The choices for `path` (repo-relative, '/' separators), narrowest first. A folder offers
    /// itself and its top folder; a file adds itself and its ending. Duplicates are left out.
    static QList<IgnoreChoice> choicesFor(const QString &path, bool isFolder);

    /// `.gitignore` with `add` in GitEase's section and `remove` taken out of it, the section sorted
    /// and without repeats. A line already written elsewhere in the file is not added again.
    static QByteArray updated(const QByteArray &gitignore, const QStringList &add, const QStringList &remove = {});

    /// The lines in GitEase's section, in file order.
    static QStringList addedByGitEase(const QByteArray &gitignore);

    /// `part` with the characters `.gitignore` treats as wildcards or comments escaped.
    static QString escaped(const QString &part);

    /// The line that brings back exactly `path` (repo-relative) when a rule leaves it out:
    /// "!/Assets/temp.psd", or "!/build/" for a folder.
    static QString exceptionFor(const QString &path, bool isFolder);

    /// `gitignore` without line `lineNumber` (1-based), but only when that line still reads
    /// `expected`; otherwise it is returned unchanged, so a list edited meanwhile is never damaged.
    static QByteArray withoutLine(const QByteArray &gitignore, int lineNumber, const QString &expected);

    /// Every rule in `gitignore`: the lines that are not empty and not comments, in file order.
    static QList<IgnoreRule> rulesOf(const QByteArray &gitignore);

    /// The records of `git check-ignore -v -z` output: source, line number, pattern, path, each
    /// ended by NUL. A record that doesn't read as one is skipped.
    static QList<LeftOutMatch> parseCheckIgnore(const QByteArray &output);

    /// Whether `listPath` from a LeftOutMatch is a list inside the project GitEase may change: a
    /// `.gitignore` with a relative path, not one inside `.git` or outside the project.
    static bool isProjectList(const QString &listPath);
};

} // namespace gitease::core
