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
    QStringList viewerFiles; ///< the files the Content Viewer shows, as paths in the project
    bool viewerPinned = true;
    int chosenPlace = -1;    ///< the snapshot whose page is on screen, 0 the newest of the version; -1 none
    bool anchorShown = false; ///< the control the step's `value` names is on screen
    bool filled = false;     ///< the control the step's `value` names holds something: words, a choice
    bool filledOther = false; ///< that control holds something, but not the words or choice the step asks for
    int clicks = 0;          ///< clicks on the controls the step points at since it started
    int notes = 0;           ///< notes on the version's snapshots

    /// The facts of a project with status `status` and kept work `kept`; screen and mode stay empty.
    static TourFacts from(const RepoStatus &status, const QList<PutAsideEntry> &kept);
};

/// When a step counts as done. Manual steps wait for Next; every other one moves on by itself once
/// it holds. The ones that name something (a section, a file, a control) take it from the step's `value`.
enum class TourCondition {
    Manual,
    SectionShown,    ///< the section `value` is on screen ("files", "activity", "allVersions", "help", ...)
    FileShown,       ///< the Content Viewer shows the file `value` (a path ending)
    AnchorShown,     ///< the control `value` came on screen, a dialog's field for one
    Filled,          ///< the control `value` holds something: a title written, a name, a choice made
    FilledOther,     ///< the control `value` holds something other than what the step asks for: for hints
    Clicked,         ///< one of the controls the step points at was clicked
    PinChanged,      ///< the Content Viewer was pinned or unpinned
    ViewerFloats,    ///< the Content Viewer floats over the window (not pinned)
    ViewerClosed,    ///< the Content Viewer shows no file any more (its close was pressed)
    ChosenOlder,     ///< a snapshot older than the newest one is on screen
    LatestChosen,    ///< the newest snapshot is on screen: for hints, "pick an older one"
    ChosenRewindable,///< an older snapshot is on screen whose later ones are all on this computer alone
    NotRewindable,   ///< a snapshot is on screen that the version can't be rewound to: for hints
    Rewound,         ///< the version went back to an older snapshot
    NoteAdded,       ///< a note was added to a snapshot (tags and settings, also in the shared history, don't count)
    FilesChanged,    ///< a file in the folder changed
    FilesCleared,    ///< the changed files were all dealt with (saved, put aside or thrown away)
    Saved,           ///< the person saved a snapshot: one more not uploaded yet, not while visiting or deciding
    HeadMoved,       ///< the version's newest snapshot changed (Sync brought someone's in), not while visiting or deciding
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
    QString id;                 ///< also names its wording, tutorial.step.<id>.title / .body / .hint
    QString chapter;
    QString anchor;             ///< the controls it points at (ui::markTourAnchor), "a,b"; empty points at nothing
    TourCondition done = TourCondition::Manual;
    QString value;              ///< what `done` looks for: a section, a file, a control
    std::optional<TourCondition> onlyIf; ///< shown only when this holds as the step comes; otherwise passed by
    std::optional<TourCondition> hintIf; ///< while this holds the bubble says tutorial.step.<id>.hint instead
    TourAction action = TourAction::None;
    QStringList changeFiles;    ///< practice files the tutorial changes by itself as the step starts
    QString screen;             ///< the section brought on screen as the step starts ("changes", "history"); empty leaves it
    QString face;               ///< the mascot face shown until capybara_<id>.svg exists (docs/capybara_expressions.md)
    QString returnTo;           ///< for a step in a dialog or popup: the step that opens it, gone back to when it was closed
    bool typed = false;         ///< the control `value` names must hold exactly tutorial.step.<id>.type, not just anything
    bool explore = false;       ///< a step with no done whose controls take dragging and the wheel, never a click that acts
    int choose = -1;            ///< the snapshot the tutorial picks itself as the step starts, 0 the newest; -1 none
    bool autoType = false;      ///< the tutorial types those words into that control itself (implies `typed`)
    QStringList locked;         ///< fields that can't be changed during the step, an autoType step's own among them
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
    /// The first step after `chapter`'s at `index`: the next chapter's first step, or steps().size().
    int nextChapter(int index) const;
    /// The step with id `id`, or -1.
    int indexOf(const QString &id) const;
    /// The step a step at `index` leads to: the next one whose onlyIf holds for `now`, or steps().size().
    int nextShown(int index, const TourFacts &now) const;
    /// The position of step `index` in its chapter and the chapter's length, for "2 of 7".
    std::pair<int, int> placeInChapter(int index) const;

    /// Whether `condition` holds, the step having started at `start` and being at `now`; `peakChanged` is
    /// the most changed files seen since it started, and `value` what the step names (TourStep::value).
    static bool holds(TourCondition condition, const TourFacts &start, const TourFacts &now, int peakChanged,
                      const QString &value = {});
    /// Whether `typed` is the words a step asks for, `wanted`: the same apart from case and spaces.
    static bool typedRight(const QString &typed, const QString &wanted);

private:
    QList<TourStep> m_steps;
};

} // namespace gitease::core
