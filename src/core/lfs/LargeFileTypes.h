#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::core {

// One kind of big file the user can turn on, described the way they would describe it.
// `patterns` are .gitattributes patterns ("*.psd"); the first one is representative.
struct LargeFileType {
    QString id;       // stable key stored nowhere but used by the UI and tests ("design")
    QString name;     // "Photoshop and design files"
    QString examples; // "Photoshop, Illustrator, Affinity, Clip Studio"
    QStringList patterns;
};

// How much of a type a .gitattributes file already covers.
enum class TrackingState { Off, Partly, On };

// Reading and writing the part of .gitattributes that hands big files to Git LFS.
// Pure: no git, no files, no widgets.
class LargeFileTypes {
public:
    // The presets offered in "Store big files properly", in the order they are shown.
    static const QList<LargeFileType> &all();
    static const LargeFileType *find(const QString &id);

    // The patterns .gitattributes hands to Git LFS, in the order they appear.
    static QStringList trackedPatterns(const QByteArray &attributes);

    static TrackingState stateOf(const LargeFileType &type, const QStringList &tracked);

    // The names of the types `tracked` covers, e.g. "Design and painting files, Video".
    // Empty when the patterns don't belong to any of the offered types.
    static QString summarize(const QStringList &tracked);

    // .gitattributes with `add` handed to Git LFS and `remove` taken back out.
    // Lines GitEase didn't write are kept exactly as they are, and so are the file's line endings.
    static QByteArray updated(const QByteArray &attributes, const QStringList &add,
                              const QStringList &remove = {});

    // True when `path` (repo-relative, '/' separators) matches one of `patterns`.
    // Matching ignores capital letters, because the disks most people use do too.
    static bool matches(const QString &path, const QStringList &patterns);

    /// The pattern for what somebody typed as a kind of file of their own: ".exr", "exr" and "*.exr"
    /// are all "*.exr"; a name with a folder or a star in it ("renders/*.bin", "scene.blend") is kept
    /// as typed, with backslashes turned round. Empty when it can't be a pattern (nothing, a comment,
    /// a "!" exception, a quote, or a line break).
    static QString patternFor(const QString &typed);

    /// The patterns in `tracked` that belong to none of the presets: the project's own kinds.
    static QStringList ownPatterns(const QStringList &tracked);

    // The attributes GitEase writes after a pattern.
    static QString lfsAttributes() { return QStringLiteral("filter=lfs diff=lfs merge=lfs -text"); }
};

} // namespace gitease::core
