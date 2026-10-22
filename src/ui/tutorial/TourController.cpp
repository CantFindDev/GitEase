#include "ui/tutorial/TourController.h"

#include "core/i18n/Localization.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/OperationFeedback.h"
#include "ui/pages/RepositoryPage.h"
#include "ui/tutorial/TourAnchor.h"
#include "ui/tutorial/TourOverlay.h"

#include <QTimer>

#include <algorithm>

namespace gitease::ui {
namespace {

/// How often the tutorial looks for its control again, which may come and go (a notice bar).
constexpr int kFollowMs = 300;
/// How long a done step stays on screen before the next one, so the person sees it worked.
constexpr int kDoneMs = 700;

} // namespace

TourController::TourController(QWidget *cover, core::PracticeProject project, QObject *parent)
    : QObject(parent)
    , m_cover(cover)
    , m_project(std::move(project))
    , m_tour(core::Tour::shipped())
    , m_follow(new QTimer(this))
{
    m_follow->setInterval(kFollowMs);
    connect(m_follow, &QTimer::timeout, this, [this] {
        refresh();
        check();
    });
}

TourController::~TourController()
{
    delete m_overlay;
}

void TourController::start(RepositoryPage *page, core::IGitBackend *backend, int index)
{
    if (m_tour.steps().isEmpty() || !page || !backend)
        return;
    if (m_backend)
        disconnect(m_backend->state(), nullptr, this, nullptr);
    if (m_page)
        disconnect(m_page, nullptr, this, nullptr);
    m_page = page;
    m_backend = backend;
    if (!m_overlay) {
        m_overlay = new TourOverlay(m_cover);
        connect(m_overlay, &TourOverlay::nextRequested, this, [this] { goTo(m_tour.nextShown(m_index, facts())); });
        connect(m_overlay, &TourOverlay::backRequested, this, [this] { goTo(m_tour.previousShown(m_index, facts())); });
        connect(m_overlay, &TourOverlay::skipChapterRequested, this,
                [this] { goTo(m_tour.nextShown(m_tour.nextChapter(m_index) - 1, facts())); });
        connect(m_overlay, &TourOverlay::skipRequested, this, &TourController::stop);
        connect(m_overlay, &TourOverlay::practiceRequested, this, &TourController::practiceRequested);
        connect(m_overlay, &TourOverlay::chapterChosen, this, [this](int chapter) {
            goTo(std::max(0, m_tour.chapterStart(m_tour.chapters().value(chapter))));
        });
        connect(m_overlay, &TourOverlay::changeRequested, this, [this] {
            const core::TourStep &step = m_tour.steps().at(m_index);
            if (m_backend && m_project.forMe.contains(step.changeFile))
                whenSucceeded(m_overlay, m_backend->changePracticeFile(m_project.forMe.value(step.changeFile)), [] {});
        });
    }
    connect(m_backend->state(), &core::RepositoryState::statusChanged, this, &TourController::check);
    connect(m_backend->state(), &core::RepositoryState::putAsideChanged, this, &TourController::check);
    connect(m_page, &RepositoryPage::sectionChanged, this, &TourController::check);
    connect(m_page, &QObject::destroyed, this, &TourController::stop);
    m_running = true;
    m_follow->start();
    enter(std::clamp(index, 0, int(m_tour.steps().size()) - 1));
}

void TourController::stop()
{
    if (!m_running)
        return;
    m_running = false;
    m_follow->stop();
    if (m_overlay)
        m_overlay->hide();
    emit stopped();
}

void TourController::setAdvancedMode(bool advanced)
{
    m_advanced = advanced;
    check();
}

void TourController::enter(int index)
{
    m_index = index;
    m_moving = false;
    const core::TourStep &step = m_tour.steps().at(index);
    if (m_page && !step.screen.isEmpty())
        m_page->showSection(step.screen);
    if (m_backend && step.action != core::TourAction::None) {
        const core::PracticeChange &change = step.action == core::TourAction::TeammateStory ? m_project.teammateStory
                                                                                              : m_project.teammateTitle;
        QPointer<core::IGitBackend> backend = m_backend;
        // Once it is online, the rail shows it waiting the way a real teammate's work would.
        whenSucceeded(m_overlay, m_backend->saveAsPracticeTeammate(m_project, change, core::PracticeProject::onlineFolder()),
                      [backend] {
                          if (backend)
                              backend->checkOnline();
                      });
    }
    m_start = facts();
    m_peakChanged = m_start.changedFiles;
    m_lastTargets.clear();
    m_lastElsewhere = false;
    if (m_overlay)
        m_overlay->hide(); // refresh() shows the new step
    refresh();
}

core::TourFacts TourController::facts() const
{
    core::TourFacts facts;
    if (m_backend)
        facts = core::TourFacts::from(m_backend->state()->status(), m_backend->state()->putAside());
    if (m_page)
        facts.screen = m_page->currentSection();
    facts.advanced = m_advanced;
    return facts;
}

void TourController::check()
{
    if (!m_running || m_moving || m_index >= m_tour.steps().size())
        return;
    const core::TourFacts now = facts();
    m_peakChanged = std::max(m_peakChanged, now.changedFiles);
    const core::TourStep &step = m_tour.steps().at(m_index);
    if (step.done == core::TourCondition::Manual || !core::Tour::holds(step.done, m_start, now, m_peakChanged))
        return;
    m_moving = true;
    const int from = m_index;
    QTimer::singleShot(kDoneMs, this, [this, from] {
        if (m_running && m_index == from)
            goTo(m_tour.nextShown(m_index, facts()));
    });
}

void TourController::refresh()
{
    if (!m_running || !m_overlay)
        return;
    if (!m_page || !m_backend) {
        stop();
        return;
    }
    const core::TourStep &step = m_tour.steps().at(m_index);
    const bool elsewhere = !m_page->isVisible() || m_page->window() != m_cover->window();
    QList<QWidget *> targets;
    if (!elsewhere) {
        for (const QString &anchor : step.anchor.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            if (QWidget *target = findTourAnchor(m_page, anchor.trimmed()))
                targets.append(target);
        }
    }
    if (m_overlay->isVisible() && targets == m_lastTargets && elsewhere == m_lastElsewhere) {
        m_overlay->follow();
        return;
    }
    m_lastTargets = targets;
    m_lastElsewhere = elsewhere;

    TourBubbleText text;
    const auto [place, count] = m_tour.placeInChapter(m_index);
    text.place = core::L(QStringLiteral("tutorial.place"), {{QStringLiteral("chapter"), core::L(QStringLiteral("tutorial.chapters.") + step.chapter)},
                                                             {QStringLiteral("step"), place},
                                                             {QStringLiteral("count"), count}});
    text.title = core::L(QStringLiteral("tutorial.step.%1.title").arg(step.id));
    text.body = core::L(QStringLiteral("tutorial.step.%1.body").arg(step.id));
    text.waiting = step.done != core::TourCondition::Manual;
    text.first = m_index == 0;
    text.last = m_index == m_tour.steps().size() - 1;
    text.offersChange = m_project.forMe.contains(step.changeFile);
    if (m_index == 0) {
        for (const QString &chapter : m_tour.chapters())
            text.chapters.append(core::L(QStringLiteral("tutorial.chapters.") + chapter));
    }
    if (elsewhere) {
        text.place.clear();
        text.title = core::L(QStringLiteral("tutorial.name"));
        text.body = core::L(QStringLiteral("tutorial.notHere"));
        text.elsewhere = true;
    }
    m_overlay->show(targets, text);
}

void TourController::goTo(int index)
{
    if (index >= m_tour.steps().size()) {
        stop();
        return;
    }
    enter(std::max(0, index));
}

} // namespace gitease::ui
