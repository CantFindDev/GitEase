#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::core {

// A file that is too big to be stored the normal way: either the online service refused it, or it
// is about to go into a snapshot and would be refused later.
struct OversizeFile {
    QString path;     // repo-relative, '/' separators
    qint64 bytes = 0; // 0 when only the name is known

    bool operator==(const OversizeFile &other) const
    {
        return path == other.path && bytes == other.bytes;
    }
};

// What GitEase offers to do about them: store that kind of file separately from now on, and turn
// the copies already inside not-yet-uploaded snapshots into the same kind of storage.
struct BigFileFix {
    QList<OversizeFile> files; // what caused it, biggest first
    QStringList kinds;         // the plain names shown to the user ("Design and painting files")
    QStringList add;           // patterns .gitattributes doesn't hand to Git LFS yet
    QStringList convert;       // every pattern covering `files`, including ones already set up

    bool isEmpty() const { return convert.isEmpty(); }
    // True when the kinds are already set up and only the snapshots still hold the file whole.
    bool onlySnapshots() const { return add.isEmpty() && !convert.isEmpty(); }
};

// Reading what the online service said about files that are too big, and working out what would
// fix it. Pure: no git, no files, no widgets.
class BigFiles {
public:
    // GitHub refuses a single file above this in a normal snapshot, and warns above half of it.
    static constexpr qint64 refusedAbove = 100LL * 1024 * 1024;
    static constexpr qint64 warnedAbove = 50LL * 1024 * 1024;

    // The files named in git's answer to a refused upload, e.g.
    //   remote: error: File art/cover.psd is 182.00 MB; this exceeds GitHub's file size limit of 100.00 MB
    // Empty when the answer was about something else. Biggest first; each file named once.
    static QList<OversizeFile> refusedFiles(const QString &gitOutput);

    // True when git's answer is the "this file is too big" one rather than any other refusal.
    static bool isTooBig(const QString &gitOutput);

    // Which files of `files` would be refused (or warned about) and aren't stored separately yet.
    // `tracked` is what .gitattributes already hands to Git LFS.
    static QList<OversizeFile> tooBigForSnapshot(const QList<OversizeFile> &files,
                                                 const QStringList &tracked,
                                                 qint64 above = warnedAbove);

    // How to store `files` separately. `tracked` keeps GitEase from offering what is already set up.
    static BigFileFix fixFor(const QList<OversizeFile> &files, const QStringList &tracked);
};

} // namespace gitease::core
