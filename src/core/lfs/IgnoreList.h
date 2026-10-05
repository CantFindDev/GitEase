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
};

} // namespace gitease::core
