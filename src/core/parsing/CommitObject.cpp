#include "core/parsing/CommitObject.h"

#include <QRegularExpression>

namespace gitease::core {

std::optional<CommitObject> parseCommitObject(const QByteArray &raw)
{
    const qsizetype split = raw.indexOf("\n\n");
    const QByteArray headers = split < 0 ? raw : raw.left(split);
    CommitObject commit;
    commit.message = split < 0 ? QByteArray() : raw.mid(split + 2);

    static const QRegularExpression author(QStringLiteral("^(.*) <([^>]*)> (\\d+ [+-]\\d{4})$"));
    for (const QByteArray &line : headers.split('\n')) {
        if (line.startsWith("tree ")) {
            commit.tree = QString::fromLatin1(line.mid(5));
        } else if (line.startsWith("parent ")) {
            commit.parents.append(QString::fromLatin1(line.mid(7)));
        } else if (line.startsWith("author ")) {
            const QRegularExpressionMatch match = author.match(QString::fromUtf8(line.mid(7)));
            if (!match.hasMatch())
                return std::nullopt;
            commit.authorName = match.captured(1);
            commit.authorEmail = match.captured(2);
            commit.authorDate = match.captured(3);
        }
    }
    if (commit.tree.size() < 40 || commit.authorDate.isEmpty())
        return std::nullopt;
    return commit;
}

} // namespace gitease::core
