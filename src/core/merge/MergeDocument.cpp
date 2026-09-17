#include "core/merge/MergeDocument.h"

namespace gitease::core {
namespace {

enum class Marker { None, Yours, Base, Separator, Theirs };

Marker markerOf(const QString &line)
{
    const int size = MergeDocument::kMarkerSize;
    if (line.size() < size)
        return Marker::None;
    const QChar c = line.at(0);
    if (c != QLatin1Char('<') && c != QLatin1Char('|') && c != QLatin1Char('=') && c != QLatin1Char('>'))
        return Marker::None;
    for (int i = 1; i < size; ++i) {
        if (line.at(i) != c)
            return Marker::None;
    }
    // Exactly `size` marker characters, then the end or a space and a label.
    if (line.size() > size && line.at(size) != QLatin1Char(' '))
        return Marker::None;
    if (c == QLatin1Char('<'))
        return Marker::Yours;
    if (c == QLatin1Char('|'))
        return Marker::Base;
    if (c == QLatin1Char('='))
        return line.size() == size ? Marker::Separator : Marker::None;
    return Marker::Theirs;
}

void appendSettled(QList<MergeChunk> &chunks, const QString &line)
{
    if (chunks.isEmpty() || chunks.last().kind != MergeChunk::Kind::Settled)
        chunks.append(MergeChunk{});
    chunks.last().lines.append(line);
}

} // namespace

int MergeDocument::conflictCount() const
{
    return int(conflictIndexes().size());
}

QList<int> MergeDocument::conflictIndexes() const
{
    QList<int> indexes;
    for (int i = 0; i < chunks.size(); ++i) {
        if (chunks[i].kind == MergeChunk::Kind::Conflict)
            indexes.append(i);
    }
    return indexes;
}

std::optional<MergeDocument> MergeDocument::parse(const QByteArray &diff3Output, const QByteArray &yoursContent)
{
    MergeDocument document;
    const QByteArray &sample = yoursContent.isEmpty() ? diff3Output : yoursContent;
    if (sample.contains("\r\n"))
        document.lineEnding = QStringLiteral("\r\n");
    document.endsWithNewline = sample.isEmpty() || sample.endsWith('\n');

    QString text = QString::fromUtf8(diff3Output);
    if (document.lineEnding == QLatin1StringView("\r\n"))
        text.replace(QLatin1StringView("\r\n"), QLatin1StringView("\n"));
    QStringList lines = text.split(QLatin1Char('\n'));
    if (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast(); // the text ended with a newline

    enum class Section { Outside, Yours, Base, Theirs } section = Section::Outside;
    MergeChunk conflict;
    conflict.kind = MergeChunk::Kind::Conflict;
    for (const QString &line : std::as_const(lines)) {
        const Marker marker = markerOf(line);
        switch (section) {
        case Section::Outside:
            if (marker == Marker::Yours) {
                section = Section::Yours;
                conflict = MergeChunk{MergeChunk::Kind::Conflict, {}, {}, {}, {}};
            } else if (marker != Marker::None) {
                return std::nullopt;
            } else {
                appendSettled(document.chunks, line);
            }
            break;
        case Section::Yours:
            if (marker == Marker::Base)
                section = Section::Base;
            else if (marker == Marker::Separator)
                section = Section::Theirs;
            else if (marker != Marker::None)
                return std::nullopt;
            else
                conflict.yours.append(line);
            break;
        case Section::Base:
            if (marker == Marker::Separator)
                section = Section::Theirs;
            else if (marker != Marker::None)
                return std::nullopt;
            else
                conflict.base.append(line);
            break;
        case Section::Theirs:
            if (marker == Marker::Theirs) {
                document.chunks.append(conflict);
                section = Section::Outside;
            } else if (marker != Marker::None) {
                return std::nullopt;
            } else {
                conflict.theirs.append(line);
            }
            break;
        }
    }
    if (section != Section::Outside)
        return std::nullopt;
    return document;
}

QList<ChunkChoice> MergeDocument::emptyChoices() const
{
    QList<ChunkChoice> choices;
    for (const MergeChunk &chunk : chunks) {
        ChunkChoice choice;
        choice.yours = QList<bool>(chunk.yours.size(), false);
        choice.theirs = QList<bool>(chunk.theirs.size(), false);
        choices.append(choice);
    }
    return choices;
}

QList<ChunkChoice> MergeDocument::allFrom(bool yours) const
{
    QList<ChunkChoice> choices = emptyChoices();
    for (int i = 0; i < chunks.size(); ++i) {
        if (chunks[i].kind != MergeChunk::Kind::Conflict)
            continue;
        QList<bool> &side = yours ? choices[i].yours : choices[i].theirs;
        side.fill(true);
        if (side.isEmpty())
            choices[i].keepNothing = true; // that side removed these lines
    }
    return choices;
}

QStringList MergeDocument::combine(const MergeChunk &chunk, const ChunkChoice &choice)
{
    QStringList fromYours;
    for (int i = 0; i < chunk.yours.size(); ++i) {
        if (i < choice.yours.size() && choice.yours[i])
            fromYours.append(chunk.yours[i]);
    }
    QStringList fromTheirs;
    for (int i = 0; i < chunk.theirs.size(); ++i) {
        if (i < choice.theirs.size() && choice.theirs[i])
            fromTheirs.append(chunk.theirs[i]);
    }
    if (choice.skipDuplicates) {
        // The second group drops lines that the first group already has, exactly as written.
        QStringList &second = choice.theirsFirst ? fromYours : fromTheirs;
        const QStringList &first = choice.theirsFirst ? fromTheirs : fromYours;
        second.removeIf([&first](const QString &line) { return first.contains(line); });
    }
    return choice.theirsFirst ? fromTheirs + fromYours : fromYours + fromTheirs;
}

QStringList MergeDocument::resultLines(const QList<ChunkChoice> &choices, QList<int> *chunkOfLine) const
{
    QStringList lines;
    for (int i = 0; i < chunks.size(); ++i) {
        const MergeChunk &chunk = chunks[i];
        const QStringList part = chunk.kind == MergeChunk::Kind::Settled
                                     ? chunk.lines
                                     : combine(chunk, i < choices.size() ? choices[i] : ChunkChoice{});
        lines += part;
        if (chunkOfLine) {
            for (qsizetype n = 0; n < part.size(); ++n)
                chunkOfLine->append(i);
        }
    }
    return lines;
}

QByteArray MergeDocument::result(const QList<ChunkChoice> &choices) const
{
    const QStringList lines = resultLines(choices);
    QString text = lines.join(lineEnding);
    if (endsWithNewline && !lines.isEmpty())
        text += lineEnding;
    return text.toUtf8();
}

} // namespace gitease::core
