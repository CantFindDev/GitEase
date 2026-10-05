#pragma once

#include "app/settings/RecentReposStore.h"

#include <QStringList>
#include <QWidget>

class QLabel;
class QGridLayout;
class QSpacerItem;
class QVBoxLayout;

namespace gitease::ui {

class EmptyState;
class GitHubSession;
class PillButton;

/// The Projects screen (docs/ui/05 §9): on the left, open a project, download one, the account and
/// the guide; on the right, recent projects as cards, or a place to drop a folder when there are none.
class WelcomePage final : public QWidget {
    Q_OBJECT
public:
    explicit WelcomePage(GitHubSession &session, QWidget *parent = nullptr);

    /// Shows `projects` as the recent cards, newest first; with none, the drop area shows instead.
    void setRecentProjects(const QList<app::RecentRepo> &projects);

signals:
    void openFolderRequested();
    void downloadRequested();
    void recentProjectChosen(const QString &folder);
    /// The person asked for a project to leave the list; the window forgets it and tells us again.
    void recentProjectRemoved(const QString &folder);
    /// "Show in folder" was chosen on a recent project's card.
    void recentProjectShowFolder(const QString &folder);
    /// A folder was dragged onto the window.
    void folderDropped(const QString &folder);
    void guideRequested();

protected:
    /// A project folder dragged onto the window opens it, which is how people expect to start.
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    /// Grows both columns with the window and keeps them together in its middle.
    void resizeEvent(QResizeEvent *event) override;

private:
    /// The room kept free around both columns.
    static QMargins margins();
    /// Sets every font, icon, width and gap on the page for `scale` (pageScale); cheap when unchanged.
    void applyScale(double scale);
    /// Puts the recent cards in as many columns as the width allows, row by row.
    void placeCards();

    /// Reads every sentence from the wording files. Called again whenever they are reloaded.
    void applyWording();

    /// The hosting service this build talks to. Becomes a per-host value once a second one exists
    /// (docs/02, "Hosting platforms"); it is a name shown to the user, never a key.
    static constexpr QLatin1StringView kHostName{"GitHub"};

    QLabel *m_title;
    QLabel *m_subtitle;
    PillButton *m_open;
    PillButton *m_download;
    QLabel *m_accountHint;
    PillButton *m_guide;
    class PresenceButton *m_you = nullptr; ///< your picture and name, above the guide
    QLabel *m_dropHint;
    QLabel *m_recentTitle;
    QWidget *m_recentArea;      ///< the scrolling column of recent cards
    QGridLayout *m_recentCards; ///< the recent cards, as many columns as fit (placeCards)
    QList<QWidget *> m_cards;   ///< one per recent project, in order
    int m_cardColumns = 0;      ///< columns the cards are placed in now; 0 = not placed yet
    EmptyState *m_empty;        ///< shown instead of the cards when there are none
    QWidget *m_content;         ///< both columns, sized and centred by resizeEvent
    QWidget *m_startColumn;     ///< the ways to start
    QWidget *m_recentColumn;    ///< the recent projects
    QWidget *m_account = nullptr; ///< the sign-in button
    QList<QSpacerItem *> m_startSpacers; ///< the gaps in the left column, grown with the page
    double m_scale = 1.0;       ///< how much the page is grown right now (pageScale)
    bool m_scaledOnce = false;
    QList<app::RecentRepo> m_recent;
};

} // namespace gitease::ui
