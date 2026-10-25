#include "ui/tutorial/TourController.h"

#include "core/i18n/Localization.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/OperationFeedback.h"
#include "ui/components/RegionSplit.h"
#include "ui/pages/RepositoryPage.h"
#include "ui/theme/Mascot.h"
#include "ui/theme/Theme.h"
#include "ui/tutorial/TourAnchor.h"
#include "ui/tutorial/TourOverlay.h"
#include "ui/tutorial/TypeOut.h"

#include <QAbstractButton>
#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QTimer>

#include <algorithm>

namespace gitease::ui {
namespace {

/// How often the tutorial looks for its controls again, which may come and go (a notice bar, a dialog).
constexpr int kFollowMs = 300;
/// How long a done step stays on screen before the next one, so the person sees it worked.
constexpr int kDoneMs = 900;
/// How long after a step starts its section is looked at again, for what reached it late.
constexpr int kSettleMs = 1200;
/// How long a step's dialog or popup may stay closed before the step that opens it comes back: long
/// enough for what its OK started to finish and count.
constexpr int kClosedMs = 2500;

} // namespace

TourController::TourController(QWidget *cover, core::PracticeProject project, QObject *parent)
    : QObject(parent)
    , m_cover(cover)
    , m_project(std::move(project))
    , m_tour(core::Tour::shipped())
    , m_follow(new QTimer(this))
    , m_fieldTyping(new TypeOut(this))
{
    m_follow->setInterval(kFollowMs);
    connect(m_follow, &QTimer::timeout, this, [this] {
        refresh();
        check();
    });
}

TourController::~TourController()
{
    updateLocks(false);
    setRails(false);
    delete m_overlay;
}

void TourController::makeOverlay()
{
    if (m_overlay)
        return;
    m_overlay = new TourOverlay(m_cover);
    connect(m_overlay, &TourOverlay::nextRequested, this, [this] { goTo(m_tour.nextShown(m_index, facts())); });
    connect(m_overlay, &TourOverlay::skipRequested, this, &TourController::confirmSkip);
    connect(m_overlay, &TourOverlay::practiceRequested, this, &TourController::practiceRequested);
    connect(m_overlay, &TourOverlay::ready, this, &TourController::onReady);
    connect(m_overlay, &TourOverlay::targetClicked, this, [this] {
        ++m_clicks;
        // After Qt has handled the click, so a toggle it flips is already flipped.
        QTimer::singleShot(0, this, &TourController::check);
    });
}

void TourController::start(RepositoryPage *page, core::IGitBackend *backend)
{
    if (m_tour.steps().isEmpty() || !page || !backend)
        return;
    makeOverlay();
    m_running = true;
    setRails(true);
    m_follow->start();
    m_page = page;
    m_backend = backend;
    connect(m_backend->state(), &core::RepositoryState::statusChanged, this, &TourController::check);
    connect(m_backend->state(), &core::RepositoryState::putAsideChanged, this, &TourController::check);
    connect(m_page, &RepositoryPage::sectionChanged, this, &TourController::check);
    connect(m_page, &QObject::destroyed, this, &TourController::stop);
    enter(0);
}

void TourController::stop()
{
    if (!m_running)
        return;
    m_running = false;
    m_fieldTyping->stop();
    updateLocks(false);
    setRails(false);
    m_follow->stop();
    if (m_overlay)
        m_overlay->hide();
    emit stopped(false);
}

void TourController::confirmSkip()
{
    QMessageBox box(QMessageBox::Question, core::L(QStringLiteral("tutorial.skipConfirm.title")),
                    core::L(QStringLiteral("tutorial.skipConfirm.body")), QMessageBox::NoButton, m_cover->window());
    QPushButton *keep = box.addButton(core::L(QStringLiteral("tutorial.skipConfirm.keep")), QMessageBox::RejectRole);
    QPushButton *skip = box.addButton(core::L(QStringLiteral("tutorial.skipConfirm.skip")), QMessageBox::AcceptRole);
    box.setDefaultButton(keep);
    box.exec();
    if (box.clickedButton() != skip || !m_running)
        return;
    m_running = false;
    m_fieldTyping->stop();
    updateLocks(false);
    setRails(false);
    m_follow->stop();
    if (m_overlay)
        m_overlay->hide();
    emit stopped(true);
}

QString TourController::currentStepId() const
{
    if (!m_running || m_index >= m_tour.steps().size())
        return {};
    return m_tour.steps().at(m_index).id;
}

void TourController::setAdvancedMode(bool advanced)
{
    m_advanced = advanced;
    check();
}

QWidget *TourController::searchRoot() const
{
    // The page's own controls, or the strip above it (Open in…), which belongs to the whole cover.
    return m_cover;
}

void TourController::enter(int index)
{
    m_index = index;
    m_moving = false;
    m_fieldTyping->stop();
    const core::TourStep &step = m_tour.steps().at(index);
    if (m_page && !step.screen.isEmpty()) {
        m_page->showSection(step.screen);
        // A snapshot saved just before may reach the rail a moment later: the newest one is shown then.
        if (step.screen == QLatin1String("history") && step.choose < 0 && m_page->chosenSnapshotPlace() == 0) {
            QPointer<RepositoryPage> page = m_page;
            QTimer::singleShot(kSettleMs, this, [this, page, index] {
                if (page && m_running && m_index == index && page->chosenSnapshotPlace() == 1)
                    page->showSection(QStringLiteral("history"));
            });
        }
    }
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
    // The tutorial's own changes in the practice folder: the person sees what changed, then works with it.
    if (m_backend) {
        for (const QString &file : step.changeFiles) {
            if (m_project.forMe.contains(file))
                whenSucceeded(m_overlay, m_backend->changePracticeFile(m_project.forMe.value(file)), [] {});
        }
    }
    m_clicks = 0;
    m_start = facts();
    m_peakChanged = m_start.changedFiles;
    m_lastTargets.clear();
    m_lastElsewhere = false;
    m_lastHint.clear();
    m_missing.invalidate();
    updateLocks();
    if (m_overlay)
        m_overlay->hide(); // refresh() shows the new step
    refresh();
}

void TourController::onReady()
{
    if (!m_running || m_index >= m_tour.steps().size())
        return;
    check();
    if (m_moving)
        return;
    const core::TourStep &step = m_tour.steps().at(m_index);
    if (!step.autoType)
        return;
    updateLocks();
    QPointer<QLineEdit> field = qobject_cast<QLineEdit *>(findTourAnchorOpen(searchRoot(), step.value));
    if (!field)
        return; // refresh() tries again once it is on screen
    m_fieldTyping->start(wantedText(step), [field](const QString &shown) {
        if (field)
            field->setText(shown);
    });
}

void TourController::updateLocks(bool keep)
{
    QList<QLineEdit *> wanted;
    if (keep && m_running && m_index < m_tour.steps().size()) {
        for (const QString &name : m_tour.steps().at(m_index).locked) {
            if (auto *field = qobject_cast<QLineEdit *>(findTourAnchorOpen(searchRoot(), name)))
                wanted.append(field);
        }
    }
    for (qsizetype index = m_locks.size() - 1; index >= 0; --index) {
        const Lock &lock = m_locks.at(index);
        if (lock.field && wanted.contains(lock.field.data()))
            continue;
        if (lock.field)
            lock.field->setReadOnly(lock.wasReadOnly);
        m_locks.removeAt(index);
    }
    for (QLineEdit *field : std::as_const(wanted)) {
        const bool held = std::any_of(m_locks.cbegin(), m_locks.cend(), [field](const Lock &lock) { return lock.field == field; });
        if (!held)
            m_locks.append({field, field->isReadOnly()});
        if (!field->isReadOnly())
            field->setReadOnly(true);
    }
}

core::TourFacts TourController::facts() const
{
    core::TourFacts facts;
    if (m_backend)
        facts = core::TourFacts::from(m_backend->state()->status(), m_backend->state()->putAside());
    if (m_page) {
        facts.screen = m_page->currentSection();
        facts.chosenPlace = m_page->chosenSnapshotPlace();
        facts.notes = m_page->noteCount();
        for (QWidget *viewer : findTourAnchors(m_page, QStringLiteral("viewer"))) {
            const QString file = tourValue(viewer);
            if (!file.isEmpty())
                facts.viewerFiles.append(file);
        }
    }
    facts.viewerPinned = RegionLayouts::instance().viewerPinned();
    facts.advanced = m_advanced;
    facts.clicks = m_clicks;
    if (m_index < m_tour.steps().size()) {
        const QString &value = m_tour.steps().at(m_index).value;
        if (!value.isEmpty()) {
            QWidget *named = findTourAnchorOpen(searchRoot(), value);
            facts.anchorShown = named != nullptr;
            const QString wanted = wantedText(m_tour.steps().at(m_index));
            const QString holds = tourValue(named);
            facts.filled = wanted.isEmpty() ? !holds.isEmpty() : core::Tour::typedRight(holds, wanted);
            facts.filledOther = !wanted.isEmpty() && !holds.isEmpty() && !facts.filled;
        }
    }
    return facts;
}

void TourController::check()
{
    if (!m_running || m_moving || m_index >= m_tour.steps().size())
        return;
    // Nothing counts while the step's words still type out: the person reads it first (onReady checks again).
    if (m_overlay && !m_overlay->isReady())
        return;
    const core::TourFacts now = facts();
    m_peakChanged = std::max(m_peakChanged, now.changedFiles);
    const core::TourStep &step = m_tour.steps().at(m_index);
    const bool done = step.done != core::TourCondition::Manual && core::Tour::holds(step.done, m_start, now, m_peakChanged, step.value);
    if (!done && !step.returnTo.isEmpty()) {
        // The dialog or popup the step happens in was closed (Cancel, a click elsewhere): back to opening it.
        const QString first = step.anchor.section(QLatin1Char(','), 0, 0).trimmed();
        if (findTourAnchorOpen(searchRoot(), first)) {
            m_missing.invalidate();
        } else if (!m_missing.isValid()) {
            m_missing.start();
        } else if (m_missing.elapsed() > kClosedMs) {
            m_missing.invalidate();
            goTo(std::max(0, m_tour.indexOf(step.returnTo)));
            return;
        }
    }
    if (!done)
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
    const core::TourStep &step = m_tour.steps().at(m_index);
    if (!m_page || !m_backend) {
        stop();
        return;
    }
    const bool elsewhere = !m_page->isVisible() || m_page->window() != m_cover->window();
    updateLocks();
    // A step that picks its snapshot itself picks it again until it shows (the rail may fill in late).
    if (step.choose >= 0 && !elsewhere && !m_moving && !m_backend->state()->status().isVisiting()
        && m_page->chosenSnapshotPlace() != step.choose)
        m_page->chooseSnapshotPlace(step.choose);
    // An autoType step whose field came on screen after its words were shown starts writing now.
    if (step.autoType && m_overlay->isVisible() && m_overlay->isReady() && !m_fieldTyping->isRunning() && !m_moving) {
        auto *field = qobject_cast<QLineEdit *>(findTourAnchorOpen(searchRoot(), step.value));
        if (field && !core::Tour::typedRight(field->text(), wantedText(step)))
            onReady();
    }
    QList<QWidget *> targets;
    if (!elsewhere) {
        for (const QString &anchor : step.anchor.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            if (QWidget *target = findTourAnchorOpen(searchRoot(), anchor.trimmed()))
                targets.append(target);
        }
    }
    const core::TourFacts now = facts();
    const QString hint = step.hintIf && core::Tour::holds(*step.hintIf, m_start, now, m_peakChanged, step.value)
                             ? core::L(QStringLiteral("tutorial.step.%1.hint").arg(step.id), {{QStringLiteral("text"), wantedText(step)}})
                             : QString();
    if (m_overlay->isVisible() && targets == m_lastTargets && elsewhere == m_lastElsewhere && hint == m_lastHint) {
        m_overlay->follow();
        return;
    }
    m_lastTargets = targets;
    m_lastElsewhere = elsewhere;
    m_lastHint = hint;

    TourBubbleText text;
    const auto [place, count] = m_tour.placeInChapter(m_index);
    text.place = core::L(QStringLiteral("tutorial.place"), {{QStringLiteral("chapter"), core::L(QStringLiteral("tutorial.chapters.") + step.chapter)},
                                                             {QStringLiteral("step"), place},
                                                             {QStringLiteral("count"), count}});
    text.title = core::L(QStringLiteral("tutorial.step.%1.title").arg(step.id));
    text.body = bodyText(step);
    text.emphasis = wantedText(step);
    text.hint = hint;
    text.mascot = tutorialMascot(step.id, step.face, QStringLiteral("lg"));
    text.waiting = step.done != core::TourCondition::Manual;
    text.lookOnly = !text.waiting && !step.explore;
    text.last = m_index == m_tour.steps().size() - 1;
    if (elsewhere) {
        text.place.clear();
        text.title = core::L(QStringLiteral("tutorial.name"));
        text.body = core::L(QStringLiteral("tutorial.notHere"));
        text.hint.clear();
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

QString TourController::wantedText(const core::TourStep &step) const
{
    return step.typed ? core::L(QStringLiteral("tutorial.step.%1.type").arg(step.id)) : QString();
}

QString TourController::bodyText(const core::TourStep &step) const
{
    // Plain words: the overlay types them out and makes the words to type stand out (TourOverlay::bodyHtml).
    return core::L(QStringLiteral("tutorial.step.%1.body").arg(step.id), {{QStringLiteral("text"), wantedText(step)}});
}

QList<QWidget *> TourController::currentTargets() const
{
    QList<QWidget *> targets;
    if (!m_running || m_index >= m_tour.steps().size())
        return targets;
    for (const QString &anchor : m_tour.steps().at(m_index).anchor.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        if (QWidget *target = findTourAnchorOpen(searchRoot(), anchor.trimmed()))
            targets.append(target);
    }
    return targets;
}

void TourController::setRails(bool on)
{
    if (on == m_rails)
        return;
    m_rails = on;
    if (on) {
        qApp->installEventFilter(this);
        // The menus would reach everything the step doesn't point at; Skip tutorial stays in the bubble.
        if (auto *window = qobject_cast<QMainWindow *>(m_cover->window())) {
            for (QAction *menu : window->menuBar()->actions()) {
                if (menu->isEnabled()) {
                    menu->setEnabled(false);
                    m_menus.append(menu);
                }
            }
        }
        return;
    }
    qApp->removeEventFilter(this);
    for (const QPointer<QAction> &menu : std::as_const(m_menus)) {
        if (menu)
            menu->setEnabled(true);
    }
    m_menus.clear();
}

bool TourController::eventFilter(QObject *watched, QEvent *event)
{
    const QEvent::Type type = event->type();
    const bool mouse = type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease || type == QEvent::MouseButtonDblClick;
    const bool key = type == QEvent::KeyPress || type == QEvent::KeyRelease || type == QEvent::ShortcutOverride;
    if (!m_running || !(mouse || key || type == QEvent::ContextMenu || type == QEvent::Shortcut))
        return QObject::eventFilter(watched, event);
    // Away from the practice project nothing is held back: other projects stay usable.
    if (!m_page || !m_page->isVisible() || m_page->window() != m_cover->window())
        return QObject::eventFilter(watched, event);
    // While the step's words type out, a key shows the rest of them at once and goes no further.
    if (m_overlay && m_overlay->isTyping() && type == QEvent::KeyPress) {
        m_overlay->finishTyping();
        return true;
    }
    if (type == QEvent::Shortcut) {
        // Quitting always works; every other shortcut would act on something the step doesn't point at.
        auto *action = qobject_cast<QAction *>(watched);
        return !(action && action->menuRole() == QAction::QuitRole);
    }
    auto *widget = qobject_cast<QWidget *>(watched);
    if (!widget)
        return QObject::eventFilter(watched, event);
    if (m_overlay && (widget == m_overlay || m_overlay->isAncestorOf(widget)))
        return false; // the bubble: Next, Skip tutorial
    QWidget *top = widget->window();
    QWidget *window = m_cover->window();
    const QList<QWidget *> targets = currentTargets();
    // A step that only shows its controls lets nothing reach them; Next is in the bubble.
    // Nor does one whose words are still typing out: its controls open once they are shown.
    const bool explore = m_index < m_tour.steps().size() && m_tour.steps().at(m_index).explore;
    const bool lookOnly = (m_index < m_tour.steps().size() && m_tour.steps().at(m_index).done == core::TourCondition::Manual && !explore)
                          || (m_overlay && !m_overlay->isReady());
    const auto onTarget = [&targets, widget, lookOnly] {
        return !lookOnly && std::any_of(targets.cbegin(), targets.cend(),
                           [widget](QWidget *target) { return target == widget || target->isAncestorOf(widget); });
    };
    // A dialog or popup the step doesn't point into (a question of its own, a problem) stays usable,
    // so nobody is ever stuck in it.
    if (top != window && std::none_of(targets.cbegin(), targets.cend(), [top](QWidget *target) { return target->window() == top; }))
        return QObject::eventFilter(watched, event);
    if (type == QEvent::ContextMenu)
        return true; // right-click menus hold every action at once
    // A step to look around in: dragging and the wheel reach its controls, a double click or a key never.
    if (explore && (type == QEvent::MouseButtonDblClick || key))
        return true;
    if (mouse) {
        if (explore && !onTarget())
            return true; // the details a click opens look, but their buttons don't act
        // A click inside one of the step's controls (a row in a list, not only the control itself) counts.
        if (type == QEvent::MouseButtonRelease && onTarget()) {
            ++m_clicks;
            QTimer::singleShot(0, this, &TourController::check);
        }
        if (top == window) {
            // The overlay already holds back clicks outside the step's controls; the menu and status bars are not under it.
            for (QWidget *parent = widget; parent; parent = parent->parentWidget()) {
                if (qobject_cast<QMenuBar *>(parent) || qobject_cast<QStatusBar *>(parent))
                    return true;
            }
            return false;
        }
        return !onTarget();
    }
    // Keys go to the focused control: only the step's own take them. Return and Enter only press a
    // button the step points at, never a dialog's default button from a field.
    if (!onTarget())
        return true;
    if (type != QEvent::ShortcutOverride) {
        const int pressed = static_cast<QKeyEvent *>(event)->key();
        if ((pressed == Qt::Key_Return || pressed == Qt::Key_Enter || pressed == Qt::Key_Escape) && !qobject_cast<QAbstractButton *>(widget))
            return true;
    }
    return false;
}

} // namespace gitease::ui
