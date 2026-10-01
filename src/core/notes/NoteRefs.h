#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::core {

/// One piece of a note's text: plain words, or a reference to a file picked after "#".
struct NoteRun {
    bool isFile = false;
    QString text; ///< the words, or the file's project-relative path

    bool operator==(const NoteRun &) const = default;
};

/// Splits a stored note into words and file references. A reference is stored as `#{path}`, with
/// `\}` and `\\` inside the braces for a brace or backslash in the path; `\#{` outside is a literal
/// "#{". An unclosed or empty `#{` is plain text. Pure; tested in tst_noterefs.
QList<NoteRun> parseNoteText(const QString &text);

/// The stored form of a reference to `path` (`#{path}`, escaped).
QString fileRef(const QString &path);

/// Plain words as they are stored: a literal "#{" typed by hand becomes `\#{`.
QString escapeNoteWords(const QString &words);

/// The note as a person reads it: each reference as "#" and the file's name.
QString readableNoteText(const QString &text);

/// The files a note refers to, in order, each once.
QStringList filesInNote(const QString &text);

} // namespace gitease::core
