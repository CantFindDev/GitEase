#include "core/fs/PreviewFiles.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTemporaryDir>

#include <memory>

namespace gitease::core::PreviewFiles {
namespace {

// The one folder this run keeps its copies in; QTemporaryDir removes it when the program ends.
const QTemporaryDir *folder()
{
    static const auto dir = std::make_unique<QTemporaryDir>(QDir::temp().filePath(QStringLiteral("GitEase-preview-XXXXXX")));
    return dir->isValid() ? dir.get() : nullptr;
}

} // namespace

QString store(const QByteArray &content, const QString &suffix)
{
    const QTemporaryDir *dir = folder();
    if (!dir)
        return {};
    // Named after the content, so picking the same file twice reuses the copy already written.
    QString name = QString::fromLatin1(QCryptographicHash::hash(content, QCryptographicHash::Sha1).toHex());
    if (!suffix.isEmpty())
        name += QLatin1Char('.') + suffix.toLower();
    const QString path = dir->filePath(name);
    if (QFileInfo(path).size() == content.size() && QFileInfo::exists(path))
        return path;

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size() || !file.commit())
        return {};
    return path;
}

} // namespace gitease::core::PreviewFiles
