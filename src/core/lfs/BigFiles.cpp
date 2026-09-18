#include "core/lfs/BigFiles.h"

#include "core/lfs/LargeFileTypes.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>

namespace gitease::core {
namespace {

// "File art/cover.psd is 182.00 MB; this exceeds GitHub's file size limit of 100.00 MB", and the
// warning that uses the same shape. The path is taken as short as possible, so a name containing
// " is " doesn't swallow the size.
QRegularExpression fileLine()
{
    return QRegularExpression(
        QStringLiteral("\\bFile (?<path>.+?) is (?<size>\\d+(?:[.,]\\d+)?) ?(?<unit>[KMGT]i?B|bytes|B)\\b"),
        QRegularExpression::CaseInsensitiveOption);
}

qint64 toBytes(double size, const QString &unit)
{
    const QString key = unit.toLower();
    double factor = 1;
    if (key.startsWith(QLatin1Char('k')))
        factor = 1024;
    else if (key.startsWith(QLatin1Char('m')))
        factor = 1024.0 * 1024;
    else if (key.startsWith(QLatin1Char('g')))
        factor = 1024.0 * 1024 * 1024;
    else if (key.startsWith(QLatin1Char('t')))
        factor = 1024.0 * 1024 * 1024 * 1024;
    return static_cast<qint64>(size * factor);
}

bool tracks(const QStringList &tracked, const QString &pattern)
{
    return std::any_of(tracked.cbegin(), tracked.cend(), [&pattern](const QString &known) {
        return known.compare(pattern, Qt::CaseInsensitive) == 0;
    });
}

QString translated(const char *text)
{
    return QCoreApplication::translate("BigFiles", text);
}

} // namespace

QList<OversizeFile> BigFiles::refusedFiles(const QString &gitOutput)
{
    QList<OversizeFile> files;
    QRegularExpressionMatchIterator matches = fileLine().globalMatch(gitOutput);
    while (matches.hasNext()) {
        const QRegularExpressionMatch match = matches.next();
        OversizeFile file;
        file.path = match.captured(QStringLiteral("path")).trimmed();
        QString number = match.captured(QStringLiteral("size"));
        number.replace(QLatin1Char(','), QLatin1Char('.'));
        file.bytes = toBytes(number.toDouble(), match.captured(QStringLiteral("unit")));
        if (file.path.isEmpty())
            continue;
        // git repeats itself once per push attempt; the biggest report of a file wins.
        const auto known = std::find_if(files.begin(), files.end(), [&file](const OversizeFile &seen) {
            return seen.path == file.path;
        });
        if (known == files.end())
            files.append(file);
        else if (file.bytes > known->bytes)
            known->bytes = file.bytes;
    }

    std::stable_sort(files.begin(), files.end(), [](const OversizeFile &a, const OversizeFile &b) {
        return a.bytes > b.bytes;
    });
    return files;
}

bool BigFiles::isTooBig(const QString &gitOutput)
{
    const QString text = gitOutput.toLower();
    return text.contains(QStringLiteral("gh001"))
           || text.contains(QStringLiteral("large files detected"))
           || text.contains(QStringLiteral("file size limit"))
           || text.contains(QStringLiteral("exceeds the maximum file size"));
}

QList<OversizeFile> BigFiles::tooBigForSnapshot(const QList<OversizeFile> &files,
                                                const QStringList &tracked, qint64 above)
{
    QList<OversizeFile> big;
    for (const OversizeFile &file : files) {
        if (file.bytes >= above && !LargeFileTypes::matches(file.path, tracked))
            big.append(file);
    }
    std::stable_sort(big.begin(), big.end(), [](const OversizeFile &a, const OversizeFile &b) {
        return a.bytes > b.bytes;
    });
    return big;
}

BigFileFix BigFiles::fixFor(const QList<OversizeFile> &files, const QStringList &tracked)
{
    BigFileFix fix;
    fix.files = files;
    std::stable_sort(fix.files.begin(), fix.files.end(), [](const OversizeFile &a, const OversizeFile &b) {
        return a.bytes > b.bytes;
    });

    for (const OversizeFile &file : std::as_const(fix.files)) {
        QString kind;
        QStringList patterns;

        for (const LargeFileType &type : LargeFileTypes::all()) {
            if (!LargeFileTypes::matches(file.path, type.patterns))
                continue;
            kind = type.name;
            patterns = type.patterns;
            break;
        }

        if (patterns.isEmpty()) {
            // Not one of the kinds GitEase offers: fall back to this one file's ending, which is
            // still a kind of file rather than a single name ("*.sqlite").
            const QString suffix = QFileInfo(file.path).suffix().toLower();
            if (suffix.isEmpty()) {
                patterns = {QFileInfo(file.path).fileName()};
                kind = translated("Files called \"%1\"").arg(patterns.constFirst());
            } else {
                patterns = {QStringLiteral("*.") + suffix};
                kind = translated("Files ending in .%1").arg(suffix);
            }
        }

        if (!fix.kinds.contains(kind))
            fix.kinds.append(kind);
        for (const QString &pattern : std::as_const(patterns)) {
            if (!tracks(fix.convert, pattern))
                fix.convert.append(pattern);
            if (!tracks(tracked, pattern) && !tracks(fix.add, pattern))
                fix.add.append(pattern);
        }
    }
    return fix;
}

} // namespace gitease::core
