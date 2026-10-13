#include "ui/theme/ThemeFiles.h"

#include "ui/theme/Theme.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

namespace gitease::ui::ThemeFiles {
namespace {

/// `name` as an id: what a file name can hold on every disk, never empty.
QString idFor(const QString &name)
{
    QString id = name.trimmed();
    static const QRegularExpression unusable(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]"));
    id.replace(unusable, QStringLiteral(" "));
    id = id.simplified().left(80).trimmed();
    while (id.endsWith(QLatin1Char('.')))
        id.chop(1);
    return id.isEmpty() ? QStringLiteral("theme") : id;
}

} // namespace

QString suffix()
{
    return QStringLiteral("giteasetheme");
}

QString folder()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("themes"));
}

QString idOf(const QString &name)
{
    return idFor(name);
}

QString save(const QString &name, const QByteArray &json, const QString &folder)
{
    const QString id = idFor(name);
    QDir().mkpath(folder);
    QSaveFile file(QDir(folder).filePath(id + QLatin1Char('.') + suffix()));
    if (!file.open(QIODevice::WriteOnly) || file.write(json) < 0 || !file.commit())
        return {};
    return id;
}

QString fileName(const QString &name)
{
    return idFor(name) + QLatin1Char('.') + suffix();
}

QList<InstalledTheme> installed(const QString &folder)
{
    QList<InstalledTheme> themes;
    const QDir dir(folder);
    const QStringList files = dir.entryList({QStringLiteral("*.") + suffix()}, QDir::Files, QDir::Name);
    for (const QString &name : files) {
        QFile file(dir.filePath(name));
        Theme::FileInfo info;
        if (!file.open(QIODevice::ReadOnly) || !Theme::fileComplaint(file.readAll(), &info).isEmpty())
            continue; // a file that stopped being a theme is not offered
        const QString id = QFileInfo(name).completeBaseName();
        themes.append({id, info.name.isEmpty() ? id : info.name, dir.filePath(name)});
    }
    std::sort(themes.begin(), themes.end(),
              [](const InstalledTheme &a, const InstalledTheme &b) { return a.name.localeAwareCompare(b.name) < 0; });
    return themes;
}

QString pathOf(const QString &id, const QString &folder)
{
    if (id.isEmpty() || id != idFor(id))
        return {};
    const QString path = QDir(folder).filePath(id + QLatin1Char('.') + suffix());
    return QFile::exists(path) ? path : QString();
}

QString add(const QString &source, QString *complaint, const QString &folder)
{
    QFile file(source);
    if (!file.open(QIODevice::ReadOnly)) {
        if (complaint)
            *complaint = QStringLiteral("can't be read");
        return {};
    }
    const QByteArray json = file.readAll();
    Theme::FileInfo info;
    const QString wrong = Theme::fileComplaint(json, &info);
    if (!wrong.isEmpty()) {
        if (complaint)
            *complaint = wrong;
        return {};
    }
    const QString id = idFor(info.name.isEmpty() ? QFileInfo(source).completeBaseName() : info.name);
    QDir().mkpath(folder);
    QSaveFile copy(QDir(folder).filePath(id + QLatin1Char('.') + suffix()));
    if (!copy.open(QIODevice::WriteOnly) || copy.write(json) < 0 || !copy.commit()) {
        if (complaint)
            *complaint = QStringLiteral("can't be kept");
        return {};
    }
    return id;
}

bool remove(const QString &id, const QString &folder)
{
    const QString path = pathOf(id, folder);
    return !path.isEmpty() && QFile::remove(path);
}

} // namespace gitease::ui::ThemeFiles
