#include "core/parsing/DiffParser.h"

#include <QFileInfo>
#include <QRegularExpression>

namespace gitease::core {
namespace {

QString decodeLine(QByteArrayView bytes)
{
    if (bytes.endsWith('\r'))
        bytes.chop(1);
    return QString::fromUtf8(bytes);
}

} // namespace

std::optional<ParsedDiff> parseDiff(const QByteArray &output)
{
    static const QRegularExpression hunkHeader(
        QStringLiteral(R"(^@@ -(\d+)(?:,\d+)? \+(\d+)(?:,\d+)? @@ ?(.*)$)"));

    ParsedDiff diff;
    if (output.isEmpty())
        return diff; // no differences (e.g. only ignored whitespace changed)

    const QList<QByteArray> lines = output.split('\n');
    bool sawHeader = false;
    int oldLine = 0;
    int newLine = 0;

    for (qsizetype i = 0; i < lines.size(); ++i) {
        const QByteArray &line = lines[i];
        if (line.isEmpty() && i == lines.size() - 1)
            break; // trailing newline at the end of the output

        if (line.startsWith("@@")) {
            const QRegularExpressionMatch match = hunkHeader.match(decodeLine(line));
            if (!match.hasMatch())
                return std::nullopt;
            DiffHunk hunk;
            hunk.oldStart = match.captured(1).toInt();
            hunk.newStart = match.captured(2).toInt();
            hunk.header = match.captured(3);
            oldLine = hunk.oldStart;
            newLine = hunk.newStart;
            diff.hunks.append(hunk);
            sawHeader = true;
            continue;
        }

        if (diff.hunks.isEmpty()) {
            // File header section before the first hunk.
            if (line.startsWith("diff --git") || line.startsWith("index ") || line.startsWith("--- ")
                || line.startsWith("+++ ") || line.startsWith("new file mode")
                || line.startsWith("deleted file mode") || line.startsWith("dissimilarity index")
                || line.startsWith("copy from") || line.startsWith("copy to")) {
                sawHeader = true;
            } else if (line.startsWith("old mode") || line.startsWith("new mode")) {
                diff.modeChanged = true;
                sawHeader = true;
            } else if (line.startsWith("similarity index") || line.startsWith("rename from")
                       || line.startsWith("rename to")) {
                diff.renamed = true;
                sawHeader = true;
            } else if (line.startsWith("Binary files ") || line.startsWith("GIT binary patch")) {
                diff.binary = true;
                sawHeader = true;
            } else {
                return std::nullopt;
            }
            continue;
        }

        DiffHunk &hunk = diff.hunks.last();
        const char marker = line.isEmpty() ? ' ' : line[0];
        const QByteArrayView content = line.isEmpty() ? QByteArrayView() : QByteArrayView(line).sliced(1);
        switch (marker) {
        case ' ':
            hunk.lines.append({DiffLine::Type::Context, decodeLine(content), oldLine++, newLine++});
            break;
        case '+':
            hunk.lines.append({DiffLine::Type::Added, decodeLine(content), 0, newLine++});
            break;
        case '-':
            hunk.lines.append({DiffLine::Type::Removed, decodeLine(content), oldLine++, 0});
            break;
        case '\\':
            break; // "\ No newline at end of file"
        default:
            return std::nullopt; // includes a second "diff --git": callers ask for one file at a time
        }
    }

    if (!sawHeader)
        return std::nullopt;
    return diff;
}

DiffHunk addedFileHunk(const QString &text)
{
    DiffHunk hunk;
    hunk.oldStart = 0;
    hunk.newStart = 1;
    QStringList lines = text.split(QLatin1Char('\n'));
    if (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    int number = 1;
    for (QString &line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        hunk.lines.append({DiffLine::Type::Added, line, 0, number++});
    }
    return hunk;
}

bool looksBinary(const QByteArray &content)
{
    return content.left(8000).contains('\0');
}

bool isPreviewableImagePath(const QString &path)
{
    static const QStringList extensions{
        QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("gif"),
        QStringLiteral("bmp"), QStringLiteral("svg"), QStringLiteral("ico"),  QStringLiteral("webp"),
        QStringLiteral("tif"), QStringLiteral("tiff"), QStringLiteral("tga"), QStringLiteral("icns"),
        // Photoshop keeps a flattened copy of every document; GitEase reads that (ui/imageformats).
        QStringLiteral("psd"), QStringLiteral("psb"),
    };
    return extensions.contains(QFileInfo(path).suffix(), Qt::CaseInsensitive);
}

bool isVideoPath(const QString &path)
{
    static const QStringList extensions{
        QStringLiteral("mp4"), QStringLiteral("m4v"), QStringLiteral("mov"), QStringLiteral("webm"),
        QStringLiteral("mkv"), QStringLiteral("avi"), QStringLiteral("wmv"), QStringLiteral("mpg"),
        QStringLiteral("mpeg"),
    };
    return extensions.contains(QFileInfo(path).suffix(), Qt::CaseInsensitive);
}

bool isAudioPath(const QString &path)
{
    static const QStringList extensions{
        QStringLiteral("mp3"), QStringLiteral("wav"), QStringLiteral("ogg"), QStringLiteral("flac"),
        QStringLiteral("aiff"), QStringLiteral("aif"), QStringLiteral("m4a"), QStringLiteral("opus"),
    };
    return extensions.contains(QFileInfo(path).suffix(), Qt::CaseInsensitive);
}

bool isMidiPath(const QString &path)
{
    static const QStringList extensions{QStringLiteral("mid"), QStringLiteral("midi")};
    return extensions.contains(QFileInfo(path).suffix(), Qt::CaseInsensitive);
}

bool isModelPath(const QString &path)
{
    // What the model importer that ships with Qt Quick 3D reads; .blend and .max need their own
    // programs and stay a size-only preview.
    static const QStringList extensions{
        QStringLiteral("fbx"), QStringLiteral("obj"), QStringLiteral("gltf"), QStringLiteral("glb"),
        QStringLiteral("dae"), QStringLiteral("stl"), QStringLiteral("ply"),
    };
    return extensions.contains(QFileInfo(path).suffix(), Qt::CaseInsensitive);
}

bool isMarkdownPath(const QString &path)
{
    static const QStringList extensions{QStringLiteral("md"), QStringLiteral("markdown"),
                                        QStringLiteral("mdown"), QStringLiteral("mkd")};
    return extensions.contains(QFileInfo(path).suffix(), Qt::CaseInsensitive);
}

} // namespace gitease::core
