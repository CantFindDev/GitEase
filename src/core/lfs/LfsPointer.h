#pragma once

#include <QByteArray>
#include <QString>

#include <optional>

namespace gitease::core {

/// The object id a big-file pointer names, when `content` is one (the small text Git keeps in
/// place of a file stored separately); nothing for any other content.
std::optional<QString> lfsPointerId(const QByteArray &content);

/// Where the real file for pointer `id` sits in the local big-file store under `gitCommonDir`,
/// whether it was downloaded or not.
QString lfsObjectPath(const QString &gitCommonDir, const QString &id);

} // namespace gitease::core
