#include "core/parsing/LogParser.h"

namespace gitease::core {
namespace {

constexpr char kFieldSeparator = '\x1f';
constexpr int kFieldCount = 6;

} // namespace

QStringList logFormatArguments()
{
    // Records are NUL-separated by -z; fields by the ASCII unit separator, which can't appear in
    // names, hashes or dates and practically never in descriptions.
    return {QStringLiteral("-z"), QStringLiteral("--format=%H%x1f%P%x1f%an%x1f%ae%x1f%at%x1f%B")};
}

std::optional<QList<Snapshot>> parseLog(const QByteArray &output)
{
    QList<Snapshot> snapshots;
    for (const QByteArray &record : output.split('\0')) {
        if (record.trimmed().isEmpty())
            continue;
        const QList<QByteArray> fields = record.split(kFieldSeparator);
        if (fields.size() < kFieldCount)
            return std::nullopt;

        Snapshot snapshot;
        snapshot.id = QString::fromLatin1(fields[0]).trimmed(); // -z records may start with a newline
        if (snapshot.id.size() < 40)
            return std::nullopt;
        snapshot.parents = QString::fromLatin1(fields[1]).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        snapshot.authorName = QString::fromUtf8(fields[2]);
        snapshot.authorEmail = QString::fromUtf8(fields[3]);
        bool timeOk = false;
        const qint64 seconds = fields[4].toLongLong(&timeOk);
        if (!timeOk)
            return std::nullopt;
        snapshot.when = QDateTime::fromSecsSinceEpoch(seconds);
        // A description containing the separator character is kept whole.
        snapshot.description = QString::fromUtf8(fields.mid(kFieldCount - 1).join(kFieldSeparator)).trimmed();
        snapshot.subject = snapshot.description.section(QLatin1Char('\n'), 0, 0).trimmed();
        snapshots.append(snapshot);
    }
    return snapshots;
}

std::optional<QList<FileChange>> parseNameStatus(const QByteArray &output)
{
    QList<FileChange> files;
    QList<QByteArray> tokens = output.split('\0');
    if (!tokens.isEmpty() && tokens.last().isEmpty())
        tokens.removeLast();

    for (qsizetype i = 0; i < tokens.size(); ++i) {
        const QByteArray &status = tokens[i];
        if (status.isEmpty())
            return std::nullopt;
        const char code = status[0];
        const auto nextPath = [&]() -> std::optional<QString> {
            if (i + 1 >= tokens.size())
                return std::nullopt;
            return QString::fromUtf8(tokens[++i]);
        };

        FileChange file;
        file.indexCode = code;
        switch (code) {
        case 'C': { // a copy looks like a new file to the user
            const auto source = nextPath();
            const auto copy = nextPath();
            if (!source || !copy)
                return std::nullopt;
            file.path = *copy;
            file.kind = ChangeKind::New;
            break;
        }
        case 'A':
        case 'D':
        case 'M':
        case 'T': {
            const auto path = nextPath();
            if (!path)
                return std::nullopt;
            file.path = *path;
            file.kind = code == 'A' ? ChangeKind::New : code == 'D' ? ChangeKind::Deleted : ChangeKind::Modified;
            break;
        }
        case 'R': {
            const auto from = nextPath();
            const auto to = nextPath();
            if (!from || !to)
                return std::nullopt;
            file.originalPath = *from;
            file.path = *to;
            file.kind = ChangeKind::Renamed;
            break;
        }
        default: // 'U' (unmerged) and 'X' (unknown) never appear for saved snapshots
            return std::nullopt;
        }
        files.append(file);
    }
    return files;
}

QStringList versionTipArguments()
{
    return {QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname:short)%00%(objectname)"),
            QStringLiteral("refs/heads")};
}

QStringList onlineTipArguments(const QString &remote)
{
    return {QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname:lstrip=3)%00%(objectname)"),
            QStringLiteral("refs/remotes/") + remote};
}

QList<VersionTip> parseVersionTips(const QByteArray &output)
{
    QList<VersionTip> tips;
    for (const QByteArray &line : output.split('\n')) {
        const qsizetype separator = line.indexOf('\0');
        if (separator <= 0)
            continue;
        tips.append({QString::fromUtf8(line.left(separator)), QString::fromLatin1(line.mid(separator + 1)).trimmed()});
    }
    return tips;
}

QStringList followPathArguments()
{
    return {QStringLiteral("log"), QStringLiteral("--follow"), QStringLiteral("-M"), QStringLiteral("-z"),
            QStringLiteral("--name-status"), QStringLiteral("--format=%x01%H")};
}

std::optional<QHash<QString, QString>> parseFollowPaths(const QByteArray &output)
{
    QHash<QString, QString> paths;
    const QList<QByteArray> records = output.split('\x01');
    for (qsizetype r = 1; r < records.size(); ++r) {
        QByteArray record = records.at(r);
        const qsizetype end = record.indexOf('\0');
        if (end != 40 && end != 64)
            return std::nullopt;
        const QString id = QString::fromLatin1(record.left(end));
        QList<QByteArray> fields = record.mid(end + 1).split('\0');
        while (!fields.isEmpty() && fields.last().isEmpty())
            fields.removeLast();
        if (!fields.isEmpty())
            fields.first() = fields.first().trimmed();
        if (fields.size() < 2 || fields.first().isEmpty())
            return std::nullopt;
        const char kind = fields.first().at(0);
        const bool twoPaths = kind == 'R' || kind == 'C';
        if (twoPaths && fields.size() < 3)
            return std::nullopt;
        paths.insert(id, QString::fromUtf8(fields.at(twoPaths ? 2 : 1)));
    }
    return paths;
}

} // namespace gitease::core
