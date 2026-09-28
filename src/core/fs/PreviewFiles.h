#pragma once

#include <QByteArray>
#include <QString>

namespace gitease::core::PreviewFiles {

// Writes a snapshot's copy of a file somewhere a video player or a 3D loader can open it, and
// returns that path, or an empty string when it could not be written. The copy keeps `suffix`,
// because both of those decide the format from the file ending. Identical content is written once.
// The folder belongs to this run of GitEase and is removed when it ends.
QString store(const QByteArray &content, const QString &suffix);

} // namespace gitease::core::PreviewFiles
