#pragma once

#include <QByteArray>
#include <QString>

#include <optional>

namespace gitease::core {

/// Why the built-in editor opens a file read-only (docs/07, In-house editor), or None.
enum class EditBlock { None, TooBig, NotText, LongLines, ReservedByOther, Missing };

/// A text file's words and how they are written on disk, so saving changes only the words.
struct TextFile {
    QString text;       ///< with '\n' line ends
    bool crlf = false;  ///< written with "\r\n" line ends
    bool bom = false;   ///< starts with a UTF-8 byte order mark
    bool finalNewline = false; ///< ends with a line end

    bool operator==(const TextFile &) const = default;
};

/// How the built-in editor colours a file.
enum class Syntax { Plain, CLike, Python, Shell, Json, Markdown, Ini, Yaml, Xml, Lua };

/// Deciding what the built-in editor may change, and reading and writing the text. Pure.
namespace TextEditing {

/// Files above this open read-only, with "Open in external editor".
constexpr qint64 kMaxBytes = 2 * 1024 * 1024;
/// A line longer than this (a Unity font atlas, baked data) can't be laid out without freezing the
/// window, so such a file opens empty with "Open in external editor" instead.
constexpr qsizetype kMaxLineBytes = 20000;

/// Why a file of `size` bytes whose start is `head` can't be edited here, or EditBlock::None.
/// `size` < 0 means the file is not there.
EditBlock check(qint64 size, const QByteArray &head, bool reservedByOther);

/// The text in `bytes` when it is UTF-8 without NUL bytes, else nothing.
std::optional<TextFile> decode(const QByteArray &bytes);
/// `file` as bytes, with its line ends, byte order mark and final newline as they were read.
QByteArray encode(const TextFile &file);

/// The colouring for a file named `fileName`, by its ending.
Syntax syntaxFor(const QString &fileName);

} // namespace TextEditing

} // namespace gitease::core
