#include "core/fs/FileSystemProbe.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

namespace gitease::core::FileSystemProbe {
namespace {

QString swapCase(const QString &name)
{
    QString swapped = name;
    for (QChar &c : swapped)
        c = c.isUpper() ? c.toLower() : c.toUpper();
    return swapped;
}

} // namespace

std::optional<bool> isCaseSensitive(const QString &directory)
{
    const QDir dir(directory);
    const QStringList entries =
        dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);

    for (const QString &name : entries) {
        // Non-ASCII letters have filesystem-specific case tables (e.g. Turkish dotless i), so skip them.
        const bool asciiOnly = std::all_of(name.cbegin(), name.cend(),
                                           [](QChar c) { return c.unicode() < 0x80; });
        const QString swapped = swapCase(name);
        if (!asciiOnly || swapped == name || entries.contains(swapped))
            continue; // no usable letters, or both spellings genuinely exist
        return !QFileInfo::exists(dir.filePath(swapped));
    }
    return std::nullopt;
}

} // namespace gitease::core::FileSystemProbe
