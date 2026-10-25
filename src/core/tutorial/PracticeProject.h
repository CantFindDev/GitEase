#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QList>
#include <QMap>
#include <QString>

#include <optional>

namespace gitease::core {

/// One made-up person in the practice project's history.
struct PracticePerson {
    QString name;
    QString email;
};

/// One snapshot of the practice project's made-up history: who saved it, how long ago, on which
/// version, and the files it writes (whole contents; an empty content removes the file).
struct PracticeSnapshot {
    PracticePerson author;
    int daysAgo = 0;
    QString version;
    QString title;
    QMap<QString, QByteArray> files;
};

/// A change the tutorial makes: the pretend teammate's saves, and "Change it for me".
struct PracticeChange {
    QString title;          ///< the snapshot title, for the teammate's saves
    QString path;
    QByteArray content;     ///< the file's new contents, or with `adds` a line added to its end
    bool adds = false;
};

/// The practice project the tutorial runs in (docs/07, Tutorial), read from
/// resources/tutorial/<language>/practice.json: a few made-up people, snapshots on two versions, an
/// online copy kept on this computer, and the changes the tutorial makes on the way.
struct PracticeProject {
    QList<PracticeSnapshot> history;
    PracticePerson teammate;
    PracticeChange teammateStory;   ///< arrives on the first Sync
    PracticeChange teammateTitle;   ///< arrives on the second, on the line the person changes too
    QMap<QString, PracticeChange> forMe; ///< "Change it for me", by practice file

    /// Reads the project; nullopt when the file is broken or has no history.
    static std::optional<PracticeProject> fromJson(const QByteArray &json);
    /// Reads a made-up history written as practice.json's "history"; nullopt when a snapshot is broken,
    /// the history is empty or doesn't start on main.
    static std::optional<QList<PracticeSnapshot>> historyFromJson(const QJsonArray &history);
    /// The project in `language`, or English when that language has none.
    static std::optional<PracticeProject> shipped(const QString &language);

    /// The folder the practice project is kept in when the person didn't choose one.
    static QString defaultFolder();
    /// The online copy: a folder in GitEase's own data that plays the server. The tutorial's pretend
    /// teammate saves into it.
    static QString onlineFolder();
    /// Makes defaultFolder() and onlineFolder() give these instead; empty ones restore them. Tests use it.
    static void setFolders(const QString &folder, const QString &online);
    /// Whether `folder` is a practice project GitEase made (the mark in its <git dir>/gitease/).
    static bool isPractice(const QString &folder);
    /// Deletes the practice project at `folder` and its online copy, only when GitEase marked them as its
    /// own; false when something marked couldn't be deleted (a file still open), so it can be tried again.
    static bool discard(const QString &folder);
    /// `content` with `line` added as its last line.
    static QByteArray withLineAdded(const QByteArray &content, const QByteArray &line);
};

} // namespace gitease::core
