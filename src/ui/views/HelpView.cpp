#include "ui/views/HelpView.h"

#include "ui/views/ErrorLibraryView.h"
#include "ui/views/GitConsoleView.h"

#include <QHBoxLayout>
#include <QListWidget>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

QString guideText()
{
    return HelpView::tr(
        "<h2>How GitEase works</h2>"
        "<p>GitEase keeps <b>snapshots</b> of your project folder. A snapshot is the whole project at one moment, "
        "with a short description of what you changed. Nothing is ever overwritten: you can look at any snapshot "
        "again, and go back to it.</p>"

        "<h3>The tabs</h3>"
        "<ul>"
        "<li><b>Changed files</b> — what you changed since your last snapshot. Tick the files you want to keep "
        "together, write one line about what changed, and click \"Save snapshot\".</li>"
        "<li><b>History</b> — every snapshot of the version you're working on, newest first. Click one to see what "
        "changed in it, go back to it, or start a new version from it.</li>"
        "<li><b>All versions</b> — one card per version, side by side, so you can see what each one contains and "
        "bring its work into yours.</li>"
        "<li><b>Put aside</b> — work GitEase kept safe for you: unsaved changes it moved out of the way, and "
        "backups it took before anything risky. Bring any of it back with one click.</li>"
        "</ul>"

        "<h3>Versions</h3>"
        "<p>A <b>version</b> is a separate line of snapshots, for trying an idea without touching your main work. "
        "You pick the version you're working on at the top of the window. Switching is always safe: unsaved work "
        "stays with the version you leave and comes back when you return.</p>"
        "<p>\"Bring changes from…\" copies another version's snapshots into yours. If you both changed the same "
        "files, GitEase asks you what to keep — nothing is decided behind your back.</p>"

        "<h3>Working with other people</h3>"
        "<p>The button at the top right does everything needed: it downloads your team's new snapshots, puts yours "
        "after them and uploads the result. It never overwrites anyone: if someone uploaded while you were working, "
        "GitEase gets their work first and asks you about any file you both changed.</p>"

        "<h3>Big files</h3>"
        "<p>Photos, videos, 3D scenes and Photoshop files are huge, and a project crawls if every version of them "
        "is kept in the history. Under <b>More → Big files</b> you tick the kinds of file that are big in "
        "your project, and GitEase stores those alongside the project instead of inside its history. Your folder "
        "looks exactly the same; only the storing changes, and everyone on the team gets the same setup.</p>"
        "<p>In a project set up that way you can also <b>reserve</b> a file while you work on it. Select it in "
        "\"Changed files\" and click \"Reserve this file\": everyone else sees a lock next to it and can't save "
        "changes to it until you give it back. That matters for files nobody can combine line by line — a "
        "PSD or a video is either yours or theirs.</p>"

        "<h3>Nothing is lost</h3>"
        "<p>Before anything risky — discarding changes, switching versions, syncing, restoring a file, running a Git "
        "command in this tab — GitEase keeps a copy of your files. Everything it kept is in the \"Put aside\" tab, "
        "and the red entries in the History tab are the same thing shown in time.</p>"

        "<h3>If you know Git</h3>"
        "<p>The plain words map onto Git like this: snapshot = commit, version = branch, put aside = stash, "
        "\"Sync\" = fetch, then replay your unpushed commits (rebase) on top, then push. \"Bring changes from\" is a "
        "merge that fast-forwards when it can. Big files = Git LFS, and reserving a file = git lfs lock. The history is never rewritten behind your back, and GitEase never "
        "force-pushes.</p>");
}

} // namespace

HelpView::HelpView(core::IGitBackend &backend, QWidget *parent)
    : QWidget(parent)
    , m_sections(new QListWidget(this))
    , m_pages(new QStackedWidget(this))
    , m_errors(new ErrorLibraryView(this))
{
    auto *guide = new QTextBrowser(this);
    guide->setOpenExternalLinks(true);
    guide->setHtml(guideText());

    m_sections->addItem(tr("How GitEase works"));
    m_sections->addItem(tr("What does this error mean?"));
    m_sections->addItem(tr("Run a Git command (advanced)"));
    m_sections->setMaximumWidth(260);
    m_sections->setCurrentRow(0);
    m_sections->item(0)->setToolTip(tr("A short guide in plain words"));
    m_sections->item(1)->setToolTip(tr("Look up any message GitEase showed you, by code or in your own words"));
    m_sections->item(2)->setToolTip(tr("For people who know Git: run commands in this project, with a safety backup"));

    m_pages->addWidget(guide);
    m_pages->addWidget(m_errors);
    m_pages->addWidget(new GitConsoleView(backend, this));
    connect(m_sections, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addWidget(m_sections);
    layout->addWidget(m_pages, 1);
}

void HelpView::showError(const QString &query)
{
    m_sections->setCurrentRow(1);
    m_errors->search(query);
}

} // namespace gitease::ui
