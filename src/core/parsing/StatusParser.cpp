#include "core/parsing/StatusParser.h"

#include <QList>

namespace gitease::core {
namespace {

// Splits "f1 f2 ... fN rest" into N fields plus the remainder (which may contain spaces).
std::optional<QList<QByteArray>> splitFields(const QByteArray &record, int fieldCount)
{
    QList<QByteArray> fields;
    qsizetype start = 0;
    for (int i = 0; i < fieldCount; ++i) {
        const qsizetype space = record.indexOf(' ', start);
        if (space < 0)
            return std::nullopt;
        fields.append(record.mid(start, space - start));
        start = space + 1;
    }
    if (start >= record.size())
        return std::nullopt;
    fields.append(record.mid(start));
    return fields;
}

QString decodePath(const QByteArray &bytes)
{
    return QString::fromUtf8(bytes);
}

ChangeKind kindForOrdinary(char x, char y)
{
    if (x == 'D' || y == 'D')
        return ChangeKind::Deleted;
    if (x == 'A')
        return ChangeKind::New;
    return ChangeKind::Modified;
}

bool parseHeader(const QByteArray &record, RepoStatus &status)
{
    const qsizetype space = record.indexOf(' ', 2);
    if (space < 0)
        return true; // unknown header without a value; ignore
    const QByteArray key = record.mid(2, space - 2);
    const QByteArray value = record.mid(space + 1);

    if (key == "branch.oid") {
        status.headCommit = value == "(initial)" ? QString() : QString::fromLatin1(value);
    } else if (key == "branch.head") {
        status.detached = value == "(detached)";
        status.versionName = status.detached ? QString() : decodePath(value);
    } else if (key == "branch.upstream") {
        status.upstream = decodePath(value);
    } else if (key == "branch.ab") {
        const QList<QByteArray> counts = value.split(' ');
        if (counts.size() != 2 || !counts[0].startsWith('+') || !counts[1].startsWith('-'))
            return false;
        bool aheadOk = false;
        bool behindOk = false;
        status.aheadCount = counts[0].mid(1).toInt(&aheadOk);
        status.behindCount = counts[1].mid(1).toInt(&behindOk);
        return aheadOk && behindOk;
    }
    return true;
}

} // namespace

std::optional<RepoStatus> parseStatus(const QByteArray &output)
{
    RepoStatus status;
    QList<QByteArray> records = output.split('\0');
    if (!records.isEmpty() && records.last().isEmpty())
        records.removeLast(); // output ends with a NUL terminator

    for (qsizetype i = 0; i < records.size(); ++i) {
        const QByteArray &record = records[i];
        if (record.size() < 3 || record[1] != ' ')
            return std::nullopt;

        switch (record[0]) {
        case '#':
            if (!parseHeader(record, status))
                return std::nullopt;
            break;

        case '1': { // 1 XY sub mH mI mW hH hI path
            const auto fields = splitFields(record, 8);
            if (!fields || (*fields)[1].size() != 2)
                return std::nullopt;
            const char x = (*fields)[1][0];
            const char y = (*fields)[1][1];
            status.files.append({decodePath((*fields)[8]), {}, kindForOrdinary(x, y), x, y});
            break;
        }

        case '2': { // 2 XY sub mH mI mW hH hI Xscore path NUL origPath
            const auto fields = splitFields(record, 9);
            if (!fields || (*fields)[1].size() != 2 || i + 1 >= records.size())
                return std::nullopt;
            const char x = (*fields)[1][0];
            const char y = (*fields)[1][1];
            const bool isCopy = (*fields)[8].startsWith('C');
            const QString originalPath = decodePath(records[++i]);
            status.files.append({decodePath((*fields)[9]), originalPath,
                                 isCopy ? ChangeKind::New : ChangeKind::Renamed, x, y});
            break;
        }

        case 'u': { // u XY sub m1 m2 m3 mW h1 h2 h3 path
            const auto fields = splitFields(record, 10);
            if (!fields || (*fields)[1].size() != 2)
                return std::nullopt;
            status.files.append({decodePath((*fields)[10]), {}, ChangeKind::Conflicted,
                                 (*fields)[1][0], (*fields)[1][1]});
            break;
        }

        case '?':
            status.files.append({decodePath(record.mid(2)), {}, ChangeKind::New, '?', '?'});
            break;

        case '!':
            break; // ignored files are never shown

        default:
            return std::nullopt;
        }
    }
    return status;
}

} // namespace gitease::core
