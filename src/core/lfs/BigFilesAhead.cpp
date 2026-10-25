#include "core/lfs/BigFilesAhead.h"

#include "core/lfs/LfsPointer.h"

#include <QSet>

namespace gitease::core {

bool BigFilesAhead::shouldStart(const AheadSituation &situation)
{
    if (!situation.enabled || situation.syncing || situation.running)
        return false;
    if (situation.metered && !situation.onMetered)
        return false;
    return situation.newOnline > 0;
}

QHash<QString, QStringList> BigFilesAhead::changedBlobs(const QByteArray &diffTree)
{
    QHash<QString, QStringList> blobs;
    const QList<QByteArray> fields = diffTree.split('\0');
    for (qsizetype i = 0; i + 1 < fields.size(); i += 2) {
        const QByteArray &header = fields.at(i);
        if (!header.startsWith(':'))
            break; // not the output this expects: stop rather than misread the rest
        const QList<QByteArray> parts = header.mid(1).split(' ');
        if (parts.size() < 5)
            break;
        const QByteArray &mode = parts.at(1);
        const QByteArray &status = parts.at(4);
        if ((mode != "100644" && mode != "100755") || status.isEmpty() || !QByteArrayView("AMT").contains(status.at(0)))
            continue;
        blobs[QString::fromLatin1(parts.at(3))].append(QString::fromUtf8(fields.at(i + 1)));
    }
    return blobs;
}

QStringList BigFilesAhead::pointerSized(const QByteArray &batchCheck)
{
    QStringList ids;
    for (const QByteArray &line : batchCheck.split('\n')) {
        const QList<QByteArray> parts = line.trimmed().split(' ');
        if (parts.size() != 3 || parts.at(1) != "blob")
            continue;
        bool ok = false;
        const qint64 size = parts.at(2).toLongLong(&ok);
        if (ok && size <= kPointerMaxBytes)
            ids.append(QString::fromLatin1(parts.at(0)));
    }
    return ids;
}

QList<AheadFile> BigFilesAhead::pointers(const QByteArray &batch, const QHash<QString, QStringList> &blobs)
{
    QList<AheadFile> files;
    qsizetype at = 0;
    while (at < batch.size()) {
        const qsizetype headerEnd = batch.indexOf('\n', at);
        if (headerEnd < 0)
            break;
        const QList<QByteArray> header = batch.mid(at, headerEnd - at).split(' ');
        at = headerEnd + 1;
        if (header.size() != 3 || header.at(1) != "blob")
            continue; // "<id> missing" has no content after it
        bool ok = false;
        const qint64 size = header.at(2).toLongLong(&ok);
        if (!ok || size < 0 || at + size > batch.size())
            break;
        const QByteArray content = batch.mid(at, size);
        at += size + 1; // the content is followed by a newline
        const std::optional<QString> id = lfsPointerId(content);
        const std::optional<qint64> bytes = lfsPointerSize(content);
        if (!id || !bytes)
            continue;
        for (const QString &path : blobs.value(QString::fromLatin1(header.at(0))))
            files.append(AheadFile{path, *id, *bytes, false});
    }
    return files;
}

AheadPlan BigFilesAhead::plan(const QList<AheadFile> &files, qint64 maxFileBytes)
{
    AheadPlan plan;
    QSet<QString> counted; // the same file under two names is downloaded once
    for (const AheadFile &file : files) {
        if (file.present)
            continue;
        if (maxFileBytes > 0 && file.bytes > maxFileBytes) {
            const QString pattern = excludePattern(file.path);
            if (pattern.isEmpty())
                return {};
            plan.tooBig.append(file);
            plan.exclude.append(pattern);
            continue;
        }
        plan.files.append(file);
        if (!counted.contains(file.id)) {
            counted.insert(file.id);
            plan.bytes += file.bytes;
        }
    }
    return plan;
}

QString BigFilesAhead::excludePattern(const QString &path)
{
    static const QString kUnsayable = QStringLiteral(",*?[]\\!#");
    if (path.isEmpty() || path.startsWith(QLatin1Char(' ')) || path.endsWith(QLatin1Char(' ')))
        return {};
    for (const QChar c : path) {
        if (kUnsayable.contains(c) || c == QLatin1Char('\n') || c == QLatin1Char('\r'))
            return {};
    }
    return QLatin1Char('/') + path; // a leading slash ties it to this path from the project's top
}

QStringList BigFilesAhead::people(const QByteArray &log)
{
    QStringList names;
    for (const QByteArray &field : log.split('\0')) {
        const QString name = QString::fromUtf8(field).trimmed();
        if (!name.isEmpty() && !names.contains(name))
            names.append(name);
    }
    return names;
}

} // namespace gitease::core
