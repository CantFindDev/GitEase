#pragma once

#include "core/tutorial/PracticeProject.h"

#include <QByteArray>
#include <QList>
#include <QString>

#include <optional>

namespace gitease::core {

/// A ready-made project to play with and learn from (Help → Sample projects…, docs/07): a made-up history
/// with versions and a clash waiting, and a README of things to try. Unlike the tutorial's practice
/// project it is the person's to keep.
struct SampleProject {
    QString id;          ///< also names its folder's online copy
    QString title;
    QString description;
    QString icon;        ///< an icon name from resources/icons/icons.json
    PracticeProject project; ///< only its history is used

    /// The samples in resources/samples/<language>/samples.json, or English when that language has none;
    /// empty when the file is broken. A sample written as {"fromPractice": true} takes the practice project's history.
    static QList<SampleProject> shipped(const QString &language);
    /// Reads `json`; empty when it is broken or a sample has no title or history.
    static QList<SampleProject> fromJson(const QByteArray &json, const std::optional<PracticeProject> &practice = std::nullopt);
    /// Where a copy of `sample` goes: Documents/<samples folder>/<title>, numbered when taken.
    static QString freeFolderFor(const SampleProject &sample);
    /// The online copy of `sample` in GitEase's own data, so Sync works on it too.
    static QString onlineFolderFor(const SampleProject &sample);
};

} // namespace gitease::core
