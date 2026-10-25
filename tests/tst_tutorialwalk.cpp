#include "app/settings/AppSettings.h"
#include "app/settings/ProfileStore.h"
#include "app/settings/RecentReposStore.h"
#include "core/errors/ErrorCatalog.h"
#include "core/model/FileTreeModel.h"
#include "core/github/HttpClient.h"
#include "core/i18n/Localization.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "core/tutorial/PracticeProject.h"
#include "platform/IPlatform.h"
#include "support/TempRepo.h"
#include "ui/MainWindow.h"
#include "ui/ThemeController.h"
#include "ui/WindowManager.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/online/Connections.h"
#include "ui/pages/OnboardingPage.h"
#include "ui/pages/RepositoryPage.h"
#include "ui/pages/RepositoryTabs.h"
#include "ui/preview/ThumbnailService.h"
#include "ui/shell/Profile.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Motion.h"
#include "ui/tutorial/TourAnchor.h"
#include "ui/tutorial/TourController.h"
#include "ui/tutorial/TourOverlay.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTextEdit>
#include <QTimer>
#include <QTreeView>
#include <QWheelEvent>

using namespace gitease;
using namespace gitease::core;

/// Walks the whole tutorial the way a person would, from a fresh start (no settings, no projects): the
/// introduction without any tutorial over it, then every step of the practice project, doing what each asks.
/// It checks that every step can be done, that the window never changes size and its footer stays on
/// screen, that the two "pick an older snapshot" steps give their hint when the newest one is picked,
/// and that Skip tutorial asks first. With GITEASE_UI_SHOTS set it also pictures every step there.
class TestTutorialWalk : public QObject {
    Q_OBJECT
private slots:
    void walksTheWholeTutorialFromAFreshStart()
    {
        if (qEnvironmentVariableIsEmpty("GITEASE_TUTORIAL_WALK") && qEnvironmentVariableIsEmpty("GITEASE_UI_SHOTS"))
            QSKIP("set GITEASE_TUTORIAL_WALK=1 (or GITEASE_UI_SHOTS=<folder>) to walk the tutorial in a window");
        m_out = qEnvironmentVariable("GITEASE_UI_SHOTS");
        if (!m_out.isEmpty())
            QDir().mkpath(m_out);

        QTemporaryDir place;
        qputenv("GIT_CONFIG_GLOBAL", QDir(place.path()).filePath(QStringLiteral("gitconfig")).toUtf8());
        qputenv("GIT_CONFIG_NOSYSTEM", "1");
        PracticeProject::setFolders(QDir(place.path()).filePath(QStringLiteral("GitEase practice")),
                                    QDir(place.path()).filePath(QStringLiteral("online.git")));

        const std::unique_ptr<platform::IPlatform> platform = platform::createPlatform();
        QSettings raw(QDir(place.path()).filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
        app::AppSettings settings(raw);
        app::RecentReposStore recents(raw);
        app::ProfileStore profiles(raw);
        core::QtHttpClient http(QStringLiteral("GitEase-test"));
        ui::Connections connections(*platform, settings, http);
        ui::ThemeController theme(platform->preferredWidgetStyle());
        ui::ThumbnailService::instance().setPlatform(platform.get());
        Localization::instance().load(QStringLiteral("en"), false);
        ErrorCatalog::load();
        theme.apply(settings.themeMode());
        ui::Icons::instance().load();
        ui::Motion::setEnabled(false);
        ui::Profile::install(settings, connections, qApp);
        ui::Profile::instance().useProfiles(profiles, recents);

        ui::WindowManager windows(*platform, settings, recents, theme, connections);
        windows.start();
        QTest::qWait(500);
        for (QWidget *top : QApplication::topLevelWidgets()) {
            if (auto *main = qobject_cast<ui::MainWindow *>(top))
                m_window = main;
        }
        QVERIFY(m_window);
        m_window->resize(kSize);
        QTest::qWait(300);
        const GitExecutable executable{test::TempRepo::gitPath(), platform.get()};
        GitService scratch(executable);
        windows.setBackend(&scratch, [executable](QObject *parent) -> IGitBackend * { return new GitService(executable, parent); });
        QTest::qWait(800);

        // The introduction is plain pages, with no tutorial over them: welcome, the four cards, the name,
        // signing in (passed by) and the last page, whose Finish starts the tutorial.
        auto *onboarding = m_window->findChild<ui::OnboardingPage *>();
        QVERIFY(onboarding && onboarding->isVisible());
        QVERIFY(onboarding->tutorialOffered());
        const QStringList ways{QStringLiteral("onboarding.begin"), QStringLiteral("onboarding.next"), QStringLiteral("onboarding.next"),
                               QStringLiteral("onboarding.continueWithout")};
        for (const QString &way : ways) {
            if (way == ways.at(2)) {
                const QList<QLineEdit *> fields = onboarding->findChildren<QLineEdit *>();
                QVERIFY(fields.size() >= 2);
                fields.at(0)->setText(QStringLiteral("Robin Learner"));
                fields.at(1)->setText(QStringLiteral("robin@example.com"));
            }
            QVERIFY2(pressIn(onboarding, way), qPrintable(way));
            QTest::qWait(400);
            QVERIFY(!m_window->tour() || !m_window->tour()->isRunning());
        }
        picture(QStringLiteral("introduction-end"));
        QVERIFY(pressIn(onboarding, QStringLiteral("onboarding.startTutorial")));
        QTRY_VERIFY_WITH_TIMEOUT(m_window->tour() && m_window->tour()->isRunning(), 20000);
        QCOMPARE(m_window->tour()->currentStepId(), QStringLiteral("practice"));

        walk();
        QVERIFY2(m_seen.contains(QStringLiteral("finish")), qPrintable(m_seen.join(QLatin1Char(' '))));
        QVERIFY(!m_window->tour()->isRunning());
        QVERIFY2(m_returnedAfterCancel, "Cancel on the new version's name didn't bring back the step that opens it");
        QVERIFY2(m_choseItself.contains(QStringLiteral("goBack")), "the tutorial didn't pick the snapshot to view itself");
        QVERIFY2(m_choseItself.contains(QStringLiteral("rewind")), "the tutorial didn't pick the snapshot to rewind to itself");
        QVERIFY2(m_pinned, "the Content Viewer wasn't pinned by its own pin");
        QVERIFY2(m_explored, "All versions had no canvas to look around in");
        for (const QString &step : {QStringLiteral("viewerUnpin"), QStringLiteral("viewerClose"), QStringLiteral("activityOpen"),
                                    QStringLiteral("activityLook"), QStringLiteral("timelineBack"), QStringLiteral("clashLook")})
            QVERIFY2(m_seen.contains(step), qPrintable(m_seen.join(QLatin1Char(' '))));
        // The clash is certain, so the steps that lead through it are never passed by.
        for (const QString &step : {QStringLiteral("decidePick"), QStringLiteral("decideKeep"), QStringLiteral("decideFinish")})
            QVERIFY2(m_seen.contains(step), qPrintable(m_seen.join(QLatin1Char(' '))));
        QVERIFY2(m_heldWrongWords, "a title other than the one asked for moved the tutorial on");
        QVERIFY2(m_skippedByKey, "a key didn't show the rest of a step's words at once");
        QVERIFY2(m_wroteItself, "the second save's title didn't write itself");
        QVERIFY2(m_titleLocked, "the title the tutorial wrote could be changed while picking the kind of change");
        QVERIFY2(m_hints.contains(QStringLiteral("sameFileKind")), "no hint when another kind of change was picked");
        // Once the tutorial is over, the title field is the person's again.
        for (QLineEdit *field : m_window->findChildren<QLineEdit *>()) {
            if (field->property("giteaseTourAnchor").toString() == QLatin1String("composer.title"))
                QVERIFY2(!field->isReadOnly(), "the title field stayed read-only after the tutorial");
        }
        QVERIFY2(m_railsChecked && m_railsHeld, "a button the step doesn't point at closed the Discard question");
        QCOMPARE(m_window->size(), kSize);
        // Finished, the practice project stays to play in; closing its tab deletes it with its online copy.
        const QString practice = PracticeProject::defaultFolder();
        QTest::qWait(500);
        QVERIFY(QFileInfo::exists(practice));
        QVERIFY(m_window->projects()->openRoots().contains(QDir::cleanPath(practice)));
        m_window->projects()->closeCurrent();
        QTRY_VERIFY_WITH_TIMEOUT(!QFileInfo::exists(practice), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!QFileInfo::exists(PracticeProject::onlineFolder()), 5000);

        // Again from Help: a fresh practice project, no question; Skip tutorial asks first, Keep going
        // keeps it, Skip ends it and leaves the project until its tab is closed.
        QTimer answers;
        connect(&answers, &QTimer::timeout, this, [this] { answerQuestion(); });
        answers.start(150);
        QTimer::singleShot(0, m_window, &ui::MainWindow::startTutorial);
        QTRY_VERIFY_WITH_TIMEOUT(m_window->tour() && m_window->tour()->isRunning() && !m_window->tour()->currentStepId().isEmpty(), 30000);
        QCOMPARE(m_window->tour()->currentStepId(), QStringLiteral("practice"));
        QVERIFY(PracticeProject::isPractice(practice));
        m_answer = Answer::KeepGoing;
        QTRY_VERIFY_WITH_TIMEOUT(m_window->findChild<ui::TourOverlay *>() && m_window->findChild<ui::TourOverlay *>()->isVisible(), 5000);
        QVERIFY(pressBubble(QStringLiteral("tutorial.skip")));
        QTRY_VERIFY_WITH_TIMEOUT(m_answered == 1, 5000); // "keep going"
        QVERIFY(m_window->tour()->isRunning());
        m_answer = Answer::Skip;
        QVERIFY(pressBubble(QStringLiteral("tutorial.skip")));
        QTRY_VERIFY_WITH_TIMEOUT(!m_window->tour()->isRunning(), 5000);
        QTest::qWait(500);
        QVERIFY(QFileInfo::exists(practice)); // skipped, it stays until its tab is closed
        QCOMPARE(m_window->size(), kSize);

        qInfo("WALK done: %d steps, hints and Cancel seen, Skip asked first", int(m_seen.size()));
        PracticeProject::setFolders({}, {});
        m_window->allowLeaving();
    }

private:
    enum class Answer { None, KeepGoing, Skip };
    static constexpr QSize kSize{1320, 820};

    /// Follows the tutorial step by step until it ends, doing each step; fails on a step that never moves on.
    /// A timer drives it, so it goes on inside a dialog's own event loop as a person would.
    void walk()
    {
        QTimer driver;
        connect(&driver, &QTimer::timeout, this, [this] {
            answerQuestion();
            tick();
        });
        driver.start(150);
        m_total.start();
        QTRY_VERIFY_WITH_TIMEOUT(!m_window->tour() || !m_window->tour()->isRunning() || !m_failure.isEmpty(), 600000);
        driver.stop();
        QVERIFY2(m_failure.isEmpty(), qPrintable(m_failure));
    }

    /// One look at the tutorial: a new step is pictured and done; a step still there is tried again.
    void tick()
    {
        if (!m_failure.isEmpty()) {
            // Out of any question left open, so the walk can end and say why.
            if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
                dialog->reject();
            return;
        }
        if (m_busy || !m_window->tour() || !m_window->tour()->isRunning())
            return;
        const QString id = m_window->tour()->currentStepId();
        if (id.isEmpty())
            return; // the practice project is being made
        if (m_window->size() != kSize) {
            m_failure = QStringLiteral("the window changed size on step %1").arg(id);
            return;
        }
        m_busy = true; // act() may wait; the timer must not come back in meanwhile
        if (id != m_last) {
            if (m_cancelled && m_last == QLatin1String("versionName") && id == QLatin1String("versionOpen"))
                m_returnedAfterCancel = true;
            m_last = id;
            m_seen.append(id);
            m_tries = -1;
            m_onStep.start();
        } else if (m_tries < 0 && m_onStep.elapsed() > 600) { // the step's own changes and controls came in
            m_tries = 0;
            checkFooter(id);
            picture(id);
            act(id, 0);
            m_sinceAct.start();
        } else if (m_tries >= 0 && m_sinceAct.elapsed() > 2500) {
            act(id, ++m_tries);
            m_sinceAct.start();
        }
        if (m_onStep.elapsed() > 45000)
            m_failure = QStringLiteral("stuck on step %1 (after %2)").arg(id, m_seen.join(QLatin1Char(' ')));
        m_busy = false;
    }

    /// Does what step `id` asks; `attempt` counts the times it was tried before.
    void act(const QString &id, int attempt)
    {
        if (m_checkingRails)
            return; // checkRails waits inside the question: it answers it itself
        // The step's words type out first; a key shows the rest at once, and then its controls open.
        if (auto *overlay = m_window->findChild<ui::TourOverlay *>(); overlay && overlay->isTyping()) {
            QWidget *focused = QApplication::focusWidget();
            QTest::keyClick(focused ? focused : static_cast<QWidget *>(m_window), Qt::Key_Shift);
            if (!overlay->isTyping())
                m_skippedByKey = true;
            QTest::qWait(500); // the spotlight glides over
        }
        const auto next = [this] { pressBubble(QStringLiteral("tutorial.next")) || pressBubble(QStringLiteral("tutorial.finish")); };
        static const QStringList reading{QStringLiteral("practice"), QStringLiteral("rail"), QStringLiteral("viewerLook"),
                                         QStringLiteral("activityLook"), QStringLiteral("clashLook"),

                                         QStringLiteral("rewindUndo"), QStringLiteral("reserve"), QStringLiteral("together"),
                                         QStringLiteral("finish")};
        // A question the step's own button asked (Discard, Rewind): answer it with the button the step means.
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()); box && m_answer == Answer::None) {
            for (QAbstractButton *button : box->buttons()) {
                if (ui::findTourAnchor(button, QStringLiteral("dialog.ok"))) {
                    QPointer<QAbstractButton> asked(button);
                    if (!m_railsChecked)
                        checkRails(box, button);
                    if (asked)
                        asked->click(); // the walk runs inside the question's own event loop already
                    return;
                }
            }
        }
        if (reading.contains(id)) {
            next();
            return;
        }
        if (id == QLatin1String("allVersions")) {
            chooseSection(2);
        } else if (id == QLatin1String("change")) {
            if (anchor(QStringLiteral("changes.putAside")) && page()->backend().state()->status().shownFiles().size() >= 2)
                clickFile(anchor(QStringLiteral("changes.files")), QStringLiteral("story.txt"));
        } else if (id == QLatin1String("sameFile")) {
            // The tutorial writes this title itself: nothing to type, only to watch.
            auto *field = qobject_cast<QLineEdit *>(anchor(QStringLiteral("composer.title")));
            if (field && field->isReadOnly() && !field->text().isEmpty())
                m_wroteItself = true;
        } else if (id == QLatin1String("sameFileKind")) {
            auto *field = qobject_cast<QLineEdit *>(anchor(QStringLiteral("composer.title")));
            if (field && field->isReadOnly()
                && core::Tour::typedRight(field->text(), core::L(QStringLiteral("tutorial.step.sameFile.type"))))
                m_wroteItself = m_titleLocked = true;
            auto *kind = qobject_cast<QComboBox *>(anchor(QStringLiteral("composer.convention")));
            if (!kind)
                return;
            // Another kind first, as someone might: the bubble says which one, and the step waits.
            if (attempt == 0) {
                kind->setCurrentIndex(kind->findText(QStringLiteral("fix")));
                QTest::qWait(900);
                if (bubbleShows(QStringLiteral("tutorial.step.sameFileKind.hint"), {{QStringLiteral("text"), QStringLiteral("feat")}}))
                    m_hints.insert(id);
                picture(id + QStringLiteral("-hint"));
            }
            kind->setCurrentIndex(kind->findText(core::L(QStringLiteral("tutorial.step.sameFileKind.type"))));
        } else if (id == QLatin1String("title")) {
            // Other words first, as someone might: the step must wait for the ones it asks for.
            if (attempt == 0) {
                setText(QStringLiteral("composer.title"), QStringLiteral("Blue"));
                QTest::qWait(1500);
                if (m_window->tour()->currentStepId() == id)
                    m_heldWrongWords = true;
            }
            typeAsked(id, QStringLiteral("composer.title"));
        } else if (id == QLatin1String("save") || id == QLatin1String("sameFileSave")) {
            closePopups();
            clickAnchor(QStringLiteral("composer.save"));
        } else if (id == QLatin1String("noteOpen")) {
            if (QWidget *row = anchor(QStringLiteral("history.leaveNote")))
                pressIn(row, QStringLiteral("composer.leaveNote"));
        } else if (id == QLatin1String("noteWrite")) {
            typeAsked(id, QStringLiteral("history.noteText"));
        } else if (id == QLatin1String("notePost")) {
            clickAnchor(QStringLiteral("history.notePost"));
        } else if (id == QLatin1String("versionOpen")) {
            clickAnchor(QStringLiteral("rail.versionPicker"));
        } else if (id == QLatin1String("versionNew")) {
            clickAnchor(QStringLiteral("versionPicker.new"));
        } else if (id == QLatin1String("versionName")) {
            // The first time, Cancel as someone might: the tutorial must go back to opening the list.
            if (!m_cancelled) {
                if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                    m_cancelled = true;
                    QTimer::singleShot(0, dialog, &QDialog::reject);
                }
                return;
            }
            typeAsked(id, QStringLiteral("dialog.name"));
        } else if (id == QLatin1String("versionCreate")) {
            clickAnchor(QStringLiteral("dialog.ok"));
        } else if (id == QLatin1String("versionBack")) {
            auto *list = qobject_cast<QListWidget *>(anchor(QStringLiteral("versionPicker.list")));
            if (!list) {
                clickAnchor(QStringLiteral("rail.versionPicker"));
                return;
            }
            for (int row = 0; row < list->count(); ++row) {
                QListWidgetItem *item = list->item(row);
                if (item->text().contains(QLatin1String("main")) || item->data(Qt::UserRole).toString() == QLatin1String("main")) {
                    QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualItemRect(item).center());
                    return;
                }
            }
            if (list->count() > 0) // the rows paint their names: try each in turn
                QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualItemRect(list->item(attempt % list->count())).center());
        } else if (id == QLatin1String("putAside")) {
            if (!page()->backend().state()->status().shownFiles().isEmpty())
                clickAnchor(QStringLiteral("changes.putAside"));
        } else if (id == QLatin1String("bringBackOpen")) {
            if (QWidget *card = anchor(QStringLiteral("rail.putAside")))
                QTest::mouseClick(card, Qt::LeftButton, {}, card->rect().center());
        } else if (id == QLatin1String("bringBack")) {
            clickAnchor(QStringLiteral("putAside.bringBack"));
        } else if (id == QLatin1String("discard")) {
            if (clickAnchor(QStringLiteral("dialog.ok")) || page()->backend().state()->status().shownFiles().isEmpty())
                return;
            clickFirstFile(anchor(QStringLiteral("changes.files"))); // Discard… acts on the files picked in the list
            QTest::qWait(300);
            clickAnchor(QStringLiteral("changes.discard"));
        } else if (id == QLatin1String("viewerUnpin")) {
            clickAnchor(QStringLiteral("viewer.pin"));
        } else if (id == QLatin1String("viewerClose")) {
            clickAnchor(QStringLiteral("viewer.close"));
        } else if (id == QLatin1String("activityOpen")) {
            chooseSection(1);
        } else if (id == QLatin1String("timelineBack")) {
            chooseSection(0);
        } else if (id == QLatin1String("allVersionsLook")) {
            // Looking around: the wheel reaches the canvas, a double click doesn't act, then Next.
            if (QWidget *canvas = anchor(QStringLiteral("allVersions.canvas"))) {
                QWheelEvent wheel(QPointF(canvas->rect().center()), QPointF(canvas->mapToGlobal(canvas->rect().center())), {}, {0, 120},
                                  Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                QApplication::sendEvent(canvas, &wheel);
                m_explored = true;
            }
            next();
        } else if (id == QLatin1String("viewerPin")) {
            // The floating viewer must still be there after the bubble's Next on the step before.
            if (clickAnchor(QStringLiteral("viewer.pin")))
                m_pinned = true;
        } else if (id == QLatin1String("goBack")) {
            if (page()->chosenSnapshotPlace() == 1)
                m_choseItself.insert(id);
            clickAnchor(QStringLiteral("history.goBack"));
        } else if (id == QLatin1String("returned")) {
            clickAnchor(QStringLiteral("notice.visitReturn"));
        } else if (id == QLatin1String("rewind")) {
            if (page()->chosenSnapshotPlace() == 1)
                m_choseItself.insert(id);
            if (!clickAnchor(QStringLiteral("dialog.ok")))
                clickAnchor(QStringLiteral("history.rewind"));
        } else if (id == QLatin1String("online") || id == QLatin1String("syncClash")) {
            if (attempt > 0 || id == QLatin1String("syncClash"))
                clickAnchor(QStringLiteral("rail.sync"));
        } else if (id == QLatin1String("decidePick")) {
            clickFirstFile(anchor(QStringLiteral("changes.files")));
        } else if (id == QLatin1String("decideKeep")) {
            if (QWidget *keep = anchor(QStringLiteral("decision.keepMine")))
                QTest::mouseClick(keep, Qt::LeftButton);
        } else if (id == QLatin1String("decideFinish")) {
            clickAnchor(QStringLiteral("decision.finish"));
        } else if (id == QLatin1String("help")) {
            if (QWidget *card = anchor(QStringLiteral("rail.help")))
                QTest::mouseClick(card, Qt::LeftButton, {}, card->rect().center());
        }
    }

    /// Answers the questions the walk itself raises: the practice project there already, and Skip tutorial.
    void answerQuestion()
    {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box || m_answer == Answer::None)
            return;
        const QString wanted = m_answer == Answer::KeepGoing ? core::L(QStringLiteral("tutorial.skipConfirm.keep"))
                                                             : core::L(QStringLiteral("tutorial.skipConfirm.skip"));
        for (QAbstractButton *button : box->buttons()) {
            if (button->text() == wanted) {
                ++m_answered;
                button->click();
                return;
            }
        }
    }

    ui::RepositoryPage *page() const { return m_window->projects() ? m_window->projects()->currentPage() : nullptr; }

    QWidget *anchor(const QString &name) const { return ui::findTourAnchorOpen(m_window->centralWidget(), name); }

    /// Clicks the control named `name`, later when `later` so a dialog it opens doesn't hold the walk.
    bool clickAnchor(const QString &name, bool later = true)
    {
        QWidget *target = anchor(name);
        if (!target || !target->isEnabled())
            return false;
        QPointer<QWidget> guarded(target);
        const auto click = [guarded] {
            if (!guarded)
                return;
            if (auto *button = qobject_cast<QAbstractButton *>(guarded.data()))
                button->click();
            else
                QTest::mouseClick(guarded, Qt::LeftButton, {}, guarded->rect().center());
        };
        if (later)
            QTimer::singleShot(0, this, click);
        else
            click();
        return true;
    }

    /// Types `text` into the field named `name`.
    /// The rails: clicking the question's other buttons, which the step doesn't point at, leaves it open.
    void checkRails(QWidget *question, QAbstractButton *asked)
    {
        m_railsChecked = true;
        m_checkingRails = true;
        QPointer<QAbstractButton> guarded(asked);
        for (QAbstractButton *button : question->findChildren<QAbstractButton *>()) {
            if (button != asked && button->isVisible())
                QTest::mouseClick(button, Qt::LeftButton);
        }
        QTest::qWait(300);
        m_checkingRails = false;
        m_railsHeld = guarded && guarded->isVisible();
    }

    /// Types the words step `id` asks for into the control `name`.
    void typeAsked(const QString &id, const QString &name)
    {
        setText(name, core::L(QStringLiteral("tutorial.step.%1.type").arg(id)));
    }

    void setText(const QString &name, const QString &text)
    {
        if (auto *field = qobject_cast<QLineEdit *>(anchor(name))) {
            field->setFocus();
            field->setText(text);
        }
    }

    /// Clicks the button inside `within` that says the wording `key`.
    bool pressIn(QWidget *within, const QString &key)
    {
        const QString words = core::L(key);
        for (QAbstractButton *button : within->findChildren<QAbstractButton *>()) {
            if (button->isVisible() && button->isEnabled() && button->text() == words) {
                QPointer<QAbstractButton> guarded(button);
                QTimer::singleShot(0, this, [guarded] {
                    if (guarded)
                        guarded->click();
                });
                return true;
            }
        }
        return false;
    }

    /// Clicks the tutorial bubble's button that says `key`.
    bool pressBubble(const QString &key)
    {
        auto *overlay = m_window->findChild<ui::TourOverlay *>();
        return overlay && overlay->isVisible() && pressIn(overlay, key);
    }

    /// Whether the bubble says the wording `key`, with `parameters`.
    bool bubbleShows(const QString &key, const QVariantMap &parameters = {}) const
    {
        auto *overlay = m_window->findChild<ui::TourOverlay *>();
        if (!overlay)
            return false;
        for (QLabel *label : overlay->findChildren<QLabel *>()) {
            if (label->isVisible() && label->text() == core::L(key, parameters))
                return true;
        }
        return false;
    }

    /// Chooses the rail's section `index`: 0 Timeline, 1 Activity, 2 All versions, 3 File tree.
    void chooseSection(int index)
    {
        if (auto *toggle = qobject_cast<ui::SegmentedToggle *>(anchor(QStringLiteral("rail.viewToggle"))); toggle && toggle->currentIndex() != index)
            toggle->setCurrentIndex(index);
    }

    /// Clicks the first file in the list inside `within`, opening folders on the way.
    void clickFirstFile(QWidget *within)
    {
        if (!within)
            return;
        QList<QTreeView *> trees = within->findChildren<QTreeView *>();
        if (auto *self = qobject_cast<QTreeView *>(within))
            trees.prepend(self);
        for (QTreeView *tree : std::as_const(trees)) {
            if (!tree->isVisible() || !tree->model() || tree->model()->rowCount() == 0)
                continue;
            QModelIndex index = tree->model()->index(0, 0);
            while (tree->model()->rowCount(index) > 0) {
                tree->expand(index);
                index = tree->model()->index(0, 0, index);
            }
            QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, tree->visualRect(index).center());
            return;
        }
    }

    /// Clicks the row in a list `within` for the file whose path ends in `name`, opening folders on the way.
    void clickFile(QWidget *within, const QString &name)
    {
        if (!within)
            return;
        // The list the step names may be the tree itself.
        QList<QTreeView *> trees = within->findChildren<QTreeView *>();
        if (auto *self = qobject_cast<QTreeView *>(within))
            trees.prepend(self);
        for (QTreeView *tree : std::as_const(trees)) {
            if (!tree->isVisible() || !tree->model())
                continue;
            tree->expandAll();
            const QModelIndexList found = tree->model()->match(tree->model()->index(0, 0), core::FileTreeModel::PathRole, name, 1,
                                                               Qt::MatchEndsWith | Qt::MatchRecursive);
            if (found.isEmpty())
                continue;
            const QPoint at = tree->visualRect(found.first()).center();
            QTest::mouseMove(tree->viewport(), at);
            QTest::mousePress(tree->viewport(), Qt::LeftButton, {}, at);
            QTest::mouseRelease(tree->viewport(), Qt::LeftButton, {}, at, 50);
            return;
        }
    }

    /// Closes a popup left open (the tag picker), as a click elsewhere would.
    void closePopups()
    {
        while (QWidget *popup = QApplication::activePopupWidget())
            popup->close();
    }

    /// In the practice project the footer stays inside the window.
    void checkFooter(const QString &id)
    {
        QStatusBar *footer = m_window->statusBar();
        if (!footer || !footer->isVisible() || !m_window->rect().contains(footer->geometry()))
            m_failure = QStringLiteral("the footer isn't on screen on step %1").arg(id);
    }

    /// Saves a picture of the window as step `id` shows, when pictures were asked for.
    void picture(const QString &id)
    {
        if (m_out.isEmpty())
            return;
        QPixmap picture = m_window->grab();
        if (auto *overlay = m_window->findChild<ui::TourOverlay *>(); overlay && overlay->isVisible()) {
            QPixmap layer(overlay->size() * picture.devicePixelRatio());
            layer.setDevicePixelRatio(picture.devicePixelRatio());
            layer.fill(Qt::transparent);
            overlay->render(&layer, QPoint(), QRegion(), QWidget::DrawChildren);
            QPainter painter(&picture);
            const QPoint at = overlay->mapTo(m_window, QPoint());
            painter.setClipRegion(overlay->mask().translated(at));
            painter.drawPixmap(at, layer);
        }
        // Dialogs and popups open over the window, where they stand, as the person sees them.
        {
            QPainter painter(&picture);
            for (QWidget *top : QApplication::topLevelWidgets()) {
                if (top == m_window || !top->isVisible() || !(top->isModal() || top->windowType() == Qt::Popup || top->windowType() == Qt::Dialog))
                    continue;
                painter.drawPixmap(m_window->mapFromGlobal(top->mapToGlobal(QPoint())), top->grab());
            }
        }
        picture.save(QDir(m_out).filePath(QStringLiteral("walk-%1-%2.png").arg(m_seen.size(), 2, 10, QLatin1Char('0')).arg(id)));
    }

    ui::MainWindow *m_window = nullptr;
    QString m_failure;
    bool m_cancelled = false;
    bool m_heldWrongWords = false; ///< other words than the step asked for left it waiting
    bool m_skippedByKey = false;   ///< a key showed a step's words at once
    bool m_wroteItself = false;    ///< the second save's title was written by the tutorial
    bool m_titleLocked = false;    ///< that title stayed read-only while the kind of change was picked
    bool m_railsChecked = false;
    bool m_checkingRails = false;
    bool m_railsHeld = false;      ///< the Discard question stayed open when its other button was clicked
    bool m_returnedAfterCancel = false;
    QString m_last;
    int m_tries = 0;
    bool m_busy = false;
    QElapsedTimer m_onStep;
    QElapsedTimer m_sinceAct;
    QElapsedTimer m_total;
    QString m_out;
    QStringList m_seen;
    QSet<QString> m_hints;
    QSet<QString> m_choseItself;   ///< steps whose snapshot the tutorial picked itself
    bool m_pinned = false;
    bool m_explored = false;       ///< the All versions canvas was there to look around in         ///< the floating Content Viewer stayed open until its pin was pressed
    Answer m_answer = Answer::None;
    int m_answered = 0;
};

/// The walk takes several minutes, past Qt Test's own five-minute limit for one test.
int main(int argc, char *argv[])
{
    if (qEnvironmentVariableIsEmpty("QTEST_FUNCTION_TIMEOUT"))
        qputenv("QTEST_FUNCTION_TIMEOUT", "1500000");
    QApplication app(argc, argv);
    TestTutorialWalk test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_tutorialwalk.moc"
