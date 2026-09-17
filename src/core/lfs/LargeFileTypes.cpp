#include "core/lfs/LargeFileTypes.h"

#include <QCoreApplication>
#include <QRegularExpression>

#include <algorithm>
#include <initializer_list>

namespace gitease::core {
namespace {

struct RawType {
    const char *id;
    const char *name;
    const char *examples;
    std::initializer_list<const char *> patterns;
};

// Kept deliberately short: every pattern here is a kind of file that is normally big and that Git
// would otherwise store again in full on every change.
const RawType kTypes[] = {
    {"design", QT_TRANSLATE_NOOP("LargeFileTypes", "Design and painting files"),
     QT_TRANSLATE_NOOP("LargeFileTypes", "Photoshop, Illustrator, Affinity, Clip Studio, Krita, Procreate, InDesign"),
     {"*.psd", "*.psb", "*.ai", "*.afdesign", "*.afphoto", "*.afpub", "*.indd", "*.clip", "*.kra", "*.xcf",
      "*.pdn", "*.procreate", "*.sketch", "*.xd"}},
    {"images", QT_TRANSLATE_NOOP("LargeFileTypes", "Big picture files"),
     QT_TRANSLATE_NOOP("LargeFileTypes", "Scans, camera photos and textures (TIFF, RAW, EXR)"),
     {"*.tif", "*.tiff", "*.exr", "*.hdr", "*.tga", "*.dds", "*.raw", "*.cr2", "*.cr3", "*.nef", "*.arw",
      "*.dng", "*.orf", "*.rw2"}},
    {"models", QT_TRANSLATE_NOOP("LargeFileTypes", "3D models and scenes"),
     QT_TRANSLATE_NOOP("LargeFileTypes", "Blender, Maya, 3ds Max, Cinema 4D, ZBrush, FBX, OBJ"),
     {"*.blend", "*.blend1", "*.fbx", "*.obj", "*.3ds", "*.max", "*.ma", "*.mb", "*.c4d", "*.ztl", "*.zpr",
      "*.stl", "*.glb", "*.dae", "*.abc", "*.usd", "*.usda", "*.usdc", "*.usdz"}},
    {"audio", QT_TRANSLATE_NOOP("LargeFileTypes", "Sound and music"),
     QT_TRANSLATE_NOOP("LargeFileTypes", "Recordings and exports (WAV, MP3, FLAC, AIFF)"),
     {"*.wav", "*.aif", "*.aiff", "*.flac", "*.mp3", "*.ogg", "*.m4a", "*.aac", "*.wma"}},
    {"video", QT_TRANSLATE_NOOP("LargeFileTypes", "Video"),
     QT_TRANSLATE_NOOP("LargeFileTypes", "Footage and edits (MP4, MOV, Premiere, After Effects)"),
     {"*.mp4", "*.mov", "*.avi", "*.mkv", "*.webm", "*.wmv", "*.mpg", "*.mpeg", "*.m4v", "*.prproj", "*.aep"}},
    {"unity", QT_TRANSLATE_NOOP("LargeFileTypes", "Unity game files"),
     QT_TRANSLATE_NOOP("LargeFileTypes", "Packages, terrain, lighting and other Unity data"),
     {"*.unitypackage", "*.unity3d", "*.cubemap", "*.bundle", "*.assetbundle", "*.lighting"}},
    {"archives", QT_TRANSLATE_NOOP("LargeFileTypes", "Zipped and packed files"),
     QT_TRANSLATE_NOOP("LargeFileTypes", "Archives and installers (ZIP, 7z, RAR)"),
     {"*.zip", "*.7z", "*.rar", "*.tar", "*.gz", "*.bz2", "*.iso", "*.exe", "*.dmg"}},
};

QString translated(const char *text)
{
    return QCoreApplication::translate("LargeFileTypes", text);
}

// One .gitattributes line, split the way git reads it: a pattern, then attributes.
struct AttributeLine {
    QString pattern; // empty for comments, macros and blank lines
    QStringList attributes;
};

// git allows a quoted pattern ("my folder/*.psd"); anything else ends at the first space.
QString readPattern(QStringView line, qsizetype &position)
{
    if (line.at(position) == QLatin1Char('"')) {
        ++position;
        QString pattern;
        while (position < line.size() && line.at(position) != QLatin1Char('"')) {
            if (line.at(position) == QLatin1Char('\\') && position + 1 < line.size())
                ++position;
            pattern.append(line.at(position));
            ++position;
        }
        if (position < line.size())
            ++position; // the closing quote
        return pattern;
    }
    const qsizetype start = position;
    while (position < line.size() && !line.at(position).isSpace())
        ++position;
    return line.sliced(start, position - start).toString();
}

AttributeLine parseLine(const QString &rawLine)
{
    const QStringView line = QStringView(rawLine).trimmed();
    if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char('[')))
        return {};

    qsizetype position = 0;
    AttributeLine parsed;
    parsed.pattern = readPattern(line, position);
    parsed.attributes = line.sliced(position).toString().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    return parsed;
}

bool handedToLfs(const AttributeLine &line)
{
    return line.attributes.contains(QLatin1StringView("filter=lfs"));
}

QString quotedIfNeeded(const QString &pattern)
{
    if (!pattern.contains(QLatin1Char(' ')))
        return pattern;
    QString escaped = pattern;
    escaped.replace(QLatin1Char('\\'), QLatin1StringView("\\\\"));
    escaped.replace(QLatin1Char('"'), QLatin1StringView("\\\""));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

} // namespace

const QList<LargeFileType> &LargeFileTypes::all()
{
    // Built on first use so the names are translated with the language active by then.
    static const QList<LargeFileType> types = [] {
        QList<LargeFileType> list;
        for (const RawType &raw : kTypes) {
            LargeFileType type;
            type.id = QString::fromLatin1(raw.id);
            type.name = translated(raw.name);
            type.examples = translated(raw.examples);
            for (const char *pattern : raw.patterns)
                type.patterns.append(QString::fromLatin1(pattern));
            list.append(type);
        }
        return list;
    }();
    return types;
}

const LargeFileType *LargeFileTypes::find(const QString &id)
{
    const QList<LargeFileType> &types = all();
    const auto it = std::find_if(types.cbegin(), types.cend(),
                                 [&id](const LargeFileType &type) { return type.id == id; });
    return it == types.cend() ? nullptr : &*it;
}

QStringList LargeFileTypes::trackedPatterns(const QByteArray &attributes)
{
    QStringList patterns;
    const QStringList lines = QString::fromUtf8(attributes).split(QLatin1Char('\n'));
    for (const QString &rawLine : lines) {
        const AttributeLine line = parseLine(rawLine);
        if (!line.pattern.isEmpty() && handedToLfs(line) && !patterns.contains(line.pattern))
            patterns.append(line.pattern);
    }
    return patterns;
}

TrackingState LargeFileTypes::stateOf(const LargeFileType &type, const QStringList &tracked)
{
    const auto covered = std::count_if(type.patterns.cbegin(), type.patterns.cend(),
                                       [&tracked](const QString &pattern) { return tracked.contains(pattern); });
    if (covered == 0)
        return TrackingState::Off;
    return covered == type.patterns.size() ? TrackingState::On : TrackingState::Partly;
}

QString LargeFileTypes::summarize(const QStringList &tracked)
{
    QStringList names;
    for (const LargeFileType &type : all()) {
        if (stateOf(type, tracked) != TrackingState::Off)
            names.append(type.name);
    }
    return names.join(QCoreApplication::translate("LargeFileTypes", ", "));
}

QByteArray LargeFileTypes::updated(const QByteArray &attributes, const QStringList &add, const QStringList &remove)
{
    const QString newline = attributes.contains("\r\n") ? QStringLiteral("\r\n") : QStringLiteral("\n");

    QStringList kept;
    QStringList alreadyTracked;
    const QStringList lines = QString::fromUtf8(attributes).split(QLatin1Char('\n'));
    for (qsizetype index = 0; index < lines.size(); ++index) {
        QString rawLine = lines.at(index);
        if (rawLine.endsWith(QLatin1Char('\r')))
            rawLine.chop(1);
        if (index == lines.size() - 1 && rawLine.isEmpty())
            continue; // the newline that ended the previous line, not a line of its own

        const AttributeLine line = parseLine(rawLine);
        if (!line.pattern.isEmpty() && handedToLfs(line)) {
            if (remove.contains(line.pattern))
                continue; // this kind of file goes back to being stored the normal way
            alreadyTracked.append(line.pattern);
        }
        kept.append(rawLine);
    }

    QStringList added;
    for (const QString &pattern : add) {
        if (!alreadyTracked.contains(pattern) && !added.contains(pattern))
            added.append(pattern);
    }

    if (!added.isEmpty()) {
        if (kept.isEmpty()) {
            kept.append(QCoreApplication::translate(
                "LargeFileTypes", "# Big files in this project are stored with Git LFS. GitEase keeps this list."));
        } else if (alreadyTracked.isEmpty() && !kept.constLast().trimmed().isEmpty()) {
            kept.append(QString()); // keep someone else's lines visibly separate
        }
        for (const QString &pattern : added)
            kept.append(quotedIfNeeded(pattern) + QLatin1Char(' ') + lfsAttributes());
    }

    while (!kept.isEmpty() && kept.constLast().trimmed().isEmpty())
        kept.removeLast();
    if (kept.isEmpty())
        return {};
    return (kept.join(newline) + newline).toUtf8();
}

bool LargeFileTypes::matches(const QString &path, const QStringList &patterns)
{
    const QString name = path.section(QLatin1Char('/'), -1);
    for (const QString &pattern : patterns) {
        // A pattern without a slash matches the file's name anywhere in the project, like git does.
        const QString subject = pattern.contains(QLatin1Char('/')) ? path : name;
        const QRegularExpression expression(QRegularExpression::wildcardToRegularExpression(pattern),
                                            QRegularExpression::CaseInsensitiveOption);
        if (expression.match(subject).hasMatch())
            return true;
    }
    return false;
}

} // namespace gitease::core
