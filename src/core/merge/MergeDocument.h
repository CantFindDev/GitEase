#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace gitease::core {

// One part of a file both sides changed.
struct MergeChunk {
    enum class Kind {
        Settled,  // the same on both sides, or changed by only one side (already combined by git)
        Conflict, // both sides changed these lines differently: the user picks
    };

    Kind kind = Kind::Settled;
    QStringList lines;  // Settled: the text
    QStringList yours;  // Conflict: your lines
    QStringList base;   // Conflict: how it was before either change
    QStringList theirs; // Conflict: their lines
};

// What the user picked for one conflict.
struct ChunkChoice {
    QList<bool> yours;          // one flag per line of MergeChunk::yours
    QList<bool> theirs;         // one flag per line of MergeChunk::theirs
    bool theirsFirst = false;   // when lines from both sides are kept, their lines go first
    bool keepNothing = false;   // explicitly remove this part (nothing ticked on purpose)
    bool skipDuplicates = true; // a line ticked on both sides that reads exactly the same is kept once

    bool anyYours() const { return yours.contains(true); }
    bool anyTheirs() const { return theirs.contains(true); }
    bool isDecided() const { return keepNothing || anyYours() || anyTheirs(); }
};

// A text file both sides changed, split into settled parts and conflicts, with the file's line ending.
// Built from `git merge-file -p --diff3 --marker-size=<kMarkerSize>` so git's merge rules decide what
// counts as a conflict.
struct MergeDocument {
    static constexpr int kMarkerSize = 57; // long, odd markers can't be confused with the file's own text

    QList<MergeChunk> chunks;
    QString lineEnding = QStringLiteral("\n");
    bool endsWithNewline = true;

    int conflictCount() const;
    QList<int> conflictIndexes() const;

    // Parses merge-file output. `yoursContent` tells the line ending and whether the file ends with one.
    static std::optional<MergeDocument> parse(const QByteArray &diff3Output, const QByteArray &yoursContent);

    // Choices for every chunk (Settled chunks are ignored); nothing ticked yet.
    QList<ChunkChoice> emptyChoices() const;
    // Every line of one side ticked: "keep yours" / "keep theirs" for the whole file.
    QList<ChunkChoice> allFrom(bool yours) const;

    // The lines a conflict turns into with `choice`.
    static QStringList combine(const MergeChunk &chunk, const ChunkChoice &choice);
    // The whole file with `choices` (one per chunk).
    QByteArray result(const QList<ChunkChoice> &choices) const;
    // Same as result(), as text lines (without line endings), marking which lines belong to which chunk.
    QStringList resultLines(const QList<ChunkChoice> &choices, QList<int> *chunkOfLine = nullptr) const;
};

} // namespace gitease::core
