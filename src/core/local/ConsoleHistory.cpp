#include "core/local/ConsoleHistory.h"

#include <QDir>
#include <QFile>
#include <QSaveFile>

namespace gitease::core::ConsoleHistory {
namespace {

/// The history file inside `localFolder`.
QString pathIn(const QString &localFolder)
{
    return QDir(localFolder).filePath(QStringLiteral("console-history.txt"));
}

} // namespace

QStringList read(const QString &localFolder)
{
    if (localFolder.isEmpty())
        return {};
    QFile file(pathIn(localFolder));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (QString &line : lines)
        line = line.trimmed();
    lines.removeAll(QString());
    return lines.mid(std::max<qsizetype>(0, lines.size() - kKept));
}

bool write(const QString &localFolder, const QStringList &lines)
{
    if (localFolder.isEmpty() || !QDir().mkpath(localFolder))
        return false;
    const QStringList kept = lines.mid(std::max<qsizetype>(0, lines.size() - kKept));
    QSaveFile file(pathIn(localFolder));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write((kept.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
    return file.commit();
}

} // namespace gitease::core::ConsoleHistory
