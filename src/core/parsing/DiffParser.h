#pragma once

#include "core/model/FileDiff.h"

#include <QByteArray>
#include <QString>

#include <optional>

namespace gitease::core {

struct ParsedDiff {
    QList<DiffHunk> hunks;
    bool binary = false;       // "Binary files a/x and b/x differ"
    bool modeChanged = false;  // "old mode" / "new mode"
    bool renamed = false;      // "rename from" / "similarity index"
};

// Parses `git diff` output for a single file. Returns nullopt if the text isn't a diff.
std::optional<ParsedDiff> parseDiff(const QByteArray &output);

// Builds a single all-added hunk from a new file's text, as if diffed against nothing.
DiffHunk addedFileHunk(const QString &text);

// Git's heuristic: content with a NUL byte in the first 8000 bytes is binary.
bool looksBinary(const QByteArray &content);

// File extensions GitEase tries to show as a before/after picture.
bool isPreviewableImagePath(const QString &path);

// File extensions GitEase plays as a before/after video.
bool isVideoPath(const QString &path);

// File extensions GitEase shows as a before/after 3D model.
bool isModelPath(const QString &path);
/// Sound files the audio viewer decodes and plays.
bool isAudioPath(const QString &path);
/// MIDI files, shown as a piano roll.
bool isMidiPath(const QString &path);

// True for the file endings GitEase renders as Markdown rather than showing as plain text.
bool isMarkdownPath(const QString &path);

} // namespace gitease::core
