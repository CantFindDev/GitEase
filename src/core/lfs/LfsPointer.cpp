#include "core/lfs/LfsPointer.h"

#include <QDir>

namespace gitease::core {

std::optional<QString> lfsPointerId(const QByteArray &content)
{
    if (content.size() > 1024 || !content.startsWith("version https://git-lfs"))
        return std::nullopt;
    for (const QByteArray &line : content.split('\n')) {
        if (line.startsWith("oid sha256:")) {
            const QString id = QString::fromLatin1(line.mid(11).trimmed());
            if (id.size() == 64)
                return id;
        }
    }
    return std::nullopt;
}

std::optional<qint64> lfsPointerSize(const QByteArray &content)
{
    if (!lfsPointerId(content))
        return std::nullopt;
    for (const QByteArray &line : content.split('\n')) {
        if (line.startsWith("size ")) {
            bool ok = false;
            const qint64 size = line.mid(5).trimmed().toLongLong(&ok);
            if (ok && size >= 0)
                return size;
        }
    }
    return std::nullopt;
}

QString lfsObjectPath(const QString &gitCommonDir, const QString &id)
{
    return QDir(gitCommonDir).filePath(QStringLiteral("lfs/objects/%1/%2/%3").arg(id.left(2), id.mid(2, 2), id));
}

} // namespace gitease::core
