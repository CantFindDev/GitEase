#pragma once

#include "core/model/PutAsideEntry.h"
#include "core/model/RepoStatus.h"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace gitease::core {

/// What the tutorial looks at to tell whether a step was done (docs/07, Tutorial): the practice
/// project's state, the section on screen and Advanced mode. Read again after every change.
struct TourFacts {
    QString headCommit;
    QString versionName;
    bool visiting = false;
    bool deciding = false;   ///< files both sides changed are waiting for a choice
    int changedFiles = 0;
    int putAside = 0;        ///< work put aside, not GitEase's safety copies
    int aheadCount = 0;      ///< snapshots not uploaded yet
    QString sharedCommit;    ///< the shared history of notes and tags: moves when one is added
    QString screen;          ///< the section on screen: "changes", "history", "putAside", ...
    bool advanced = false;

    /// The facts of a project with status `status` and kept work `kept`; screen and mode stay empty.
    static TourFacts from(const RepoStatus &status, const QList<PutAsideEntry> &kept);
};

/// When a step counts as done. Manual steps wait for Next; every other one also moves on by itself.
enum class TourCondition {
    Manual,
    FilesChanged,    ///< a file in the folder changed
    FilesCleared,    ///< the changed files were all dealt with (saved, put aside or thrown away)
    Saved,           ///< a new snapshot was saved on the version, not while visiting or deciding
    ScreenHistory,   ///< a snapshot's page is on screen
    Visiting,        ///< went back to an old snapshot
    Returned,        ///< came back to the latest snapshot
    VersionChanged,  ///< another version is being worked on
    OnMain,          ///< the version "main" is being worked on
    PutAsideGrew,
    PutAsideShrank,
    Deciding,        ///< files both sides changed are waiting for a choice
    DecidedOrSynced, ///< a sync ended in choices to make, or uploaded everything
    Decided,         ///< the choices were made and the sync went on
    SharedChanged,   ///< a note or tag was added
    Advanced,        ///< Advanced mode is on
};

/// Something the tutorial does by itself when a step starts.
enum class TourAction {
    None,
    TeammateStory,   ///< the pretend teammate saves a change to the story online
    TeammateTitle,   ///< the pretend teammate changes the title online, the line the person changes next
};

/// One step: where it points, what it says and when it is done.
struct TourStep {
    QString id;                 ///< also names its wording, tutorial.step.<id>.title / .body
    QString chapter;
    QString anchor;             ///< the control it points at (ui::markTourAnchor); empty points at nothing
    TourCondition done = TourCondition::Manual;
    std::optional<TourCondition> onlyIf; ///< shown only when this holds as the step comes; otherwise passed by
    TourAction action = TourAction::None;
    QString changeFile;         ///< offers "Change it for me" on this practice file
    QString screen;             ///< the section brought on screen as the step starts ("changes", "history"); empty leaves it
};

/// The tutorial's chapters and steps, read from resources/tutorial/tour.json, and the pure rules
/// that move through them.
class Tour {
public:
    /// Reads the steps; nullopt when the file is broken or names a condition or action that doesn't exist.
    static std::optional<Tour> fromJson(const QByteArray &json);
    /// The tour shipped in resources/tutorial/tour.json; empty when it can't be read.
    static Tour shipped();

    const QList<TourStep> &steps() const { return m_steps; }
    /// The chapters in the order they come.
    QStringList chapters() const;
    /// The first step of `chapter`, or -1.
    int chapterStart(const QString &chapter) const;
    /// Where "Skip chapter" goes from step `index`: the next chapter's first step, or steps().size().
    int nextChapter(int index) const;
    /// The step a step at `index` leads to: the next one whose onlyIf holds for `now`, or steps().size().
    int nextShown(int index, const TourFacts &now) const;
    /// Back from `index`: the nearest earlier step whose onlyIf holds for `now`, or `index` at the first.
    int previousShown(int index, const TourFacts &now) const;
    /// The position of step `index` in its chapter and the chapter's length, for "2 of 7".
    std::pair<int, int> placeInChapter(int index) const;

    /// Whether `condition` holds, the step having started at `start` and being at `now`; `peakChanged` is
    /// the most changed files seen since it started.
    static bool holds(TourCondition condition, const TourFacts &start, const TourFacts &now, int peakChanged);

private:
    QList<TourStep> m_steps;
};

} // namespace gitease::core
