#pragma once

#include <QByteArray>
#include <QString>

#include <optional>

namespace gitease::core {

/// The object id a big-file pointer names, when `content` is one (the small text Git keeps in
/// place of a file stored separately); nothing for any other content.
std::optional<QString> lfsPointerId(const QByteArray &content);

/// The size of the real file a big-file pointer stands for, when `content` is one.
std::optional<qint64> lfsPointerSize(const QByteArray &content);

/// Where the real file for pointer `id` sits in the local big-file store under `gitCommonDir`,
/// whether it was downloaded or not.
QString lfsObjectPath(const QString &gitCommonDir, const QString &id);

} // namespace gitease::core
