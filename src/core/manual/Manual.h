#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::core {

/// One page of the manual (Help → Documentation): a topic in a category, written as Markdown in
/// resources/manual/<language>/<category>/<topic>.md.
struct ManualTopic {
    QString id;       ///< "<category>/<topic>", also what a link to it says: topic:<id>
    QString title;
    QString category; ///< the category's id
    QString file;     ///< relative to the language's folder

    bool operator==(const ManualTopic &) const = default;
};

/// A group of topics, in the order the manual reads.
struct ManualCategory {
    QString id;
    QString title;
    QString icon; ///< a logical icon name (icons.json)
    QList<ManualTopic> topics;

    bool operator==(const ManualCategory &) const = default;
};

namespace Manual {

/// The manual's table of contents in `language` (resources/manual/<language>/index.json), or English
/// when that language has none. Empty when there is no manual at all.
QList<ManualCategory> load(const QString &language);

/// The Markdown of `topic` in `language`, falling back to the English page; empty when neither exists.
QString text(const QString &language, const ManualTopic &topic);

/// The topic `id`, or nullptr when the manual has none by that id.
const ManualTopic *find(const QList<ManualCategory> &categories, const QString &id);

/// Every topic in reading order.
QList<ManualTopic> allTopics(const QList<ManualCategory> &categories);

/// The topics matching `query` (every word of it, ignoring case), those whose title matches first, then
/// in reading order; `texts` holds each topic's Markdown by id. Every topic for an empty query.
QList<ManualTopic> search(const QList<ManualCategory> &categories, const QHash<QString, QString> &texts, const QString &query);

} // namespace Manual
} // namespace gitease::core
