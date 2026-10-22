#include "ui/shell/EditorLauncher.h"

#include "core/i18n/Localization.h"
#include "core/local/ProjectConfig.h"
#include "core/local/SharedRecords.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/components/Buttons.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QTimer>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

namespace gitease::ui {

namespace pe = core::ProjectEditors;

namespace {

/// How long the project has to stay still before it is searched again.
constexpr int kSearchDelayMs = 1500;
/// The most things found the arrow's menu lists; Project settings lists them all.
constexpr int kMenuEntries = 12;

/// The name of the file or folder `entry` opens: "Song.flp", or the project folder's own name.
QString shownFile(const pe::Entry &entry, const QString &root)
{
    return entry.path.isEmpty() ? QFileInfo(root).fileName() : entry.path;
}

/// What the search finds in the project at `root`, and what the team chose there.
struct Found {
    QList<pe::Entry> entries;
    std::optional<QString> chosen;
};

/// Searches the project at `root` and reads the team's choice; runs on a worker thread.
Found searchProject(const QString &root)
{
    Found found;
    found.entries = pe::find(root);
    QFile config(core::SharedRecords::settingsFile(root, QStringLiteral("config.json")));
    if (config.open(QIODevice::ReadOnly))
        found.chosen = core::ProjectConfig::mainFile(config.readAll());
    return found;
}

/// Starts `program` with `entry` as planned; whether it started.
bool start(const pe::Entry &entry, const QString &root, const QString &program)
{
    const pe::LaunchPlan plan = pe::plan(entry, root, program, pe::thisSystem());
    if (plan.program.isEmpty())
        return QDesktopServices::openUrl(QUrl::fromLocalFile(plan.openFile));
    return QProcess::startDetached(plan.program, plan.arguments, plan.workingFolder);
}

} // namespace

namespace EditorLaunch {

QString programName(const pe::Entry &entry)
{
    if (entry.kind.isEmpty())
        return QFileInfo(entry.path).fileName();
    const QString name = core::L(QStringLiteral("editors.kind.") + entry.kind);
    if (entry.version.isEmpty())
        return name;
    return core::L(QStringLiteral("editors.withVersion"), {{QStringLiteral("program"), name}, {QStringLiteral("version"), entry.version}});
}

QString buttonText(const pe::Entry &entry)
{
    if (entry.kind.isEmpty())
        return core::L(QStringLiteral("editors.openFile"), {{QStringLiteral("file"), QFileInfo(entry.path).fileName()}});
    return core::L(QStringLiteral("editors.openIn"), {{QStringLiteral("program"), core::L(QStringLiteral("editors.kind.") + entry.kind)}});
}

QString iconName(const pe::Entry &entry)
{
    const pe::Kind *kind = pe::kindById(entry.kind);
    return kind ? kind->icon : QStringLiteral("external-link");
}

bool isChosenByHand(const pe::Entry &entry, const QString &localFolder)
{
    const QString chosen = pe::chosenProgram(localFolder, entry.kind);
    return !chosen.isEmpty() && QFileInfo::exists(chosen);
}

QString programFor(const pe::Entry &entry, const QString &root, const QString &localFolder)
{
    if (isChosenByHand(entry, localFolder))
        return pe::chosenProgram(localFolder, entry.kind);
    return pe::foundProgram(entry, root, pe::thisSystem(), pe::thisComputer());
}

bool chooseProgram(QWidget *parent, const pe::Entry &entry, const QString &localFolder)
{
    const pe::Places places = pe::thisComputer();
    const QString startIn = places.programFiles.isEmpty() ? places.home : places.programFiles.first();
    const QString program = QFileDialog::getOpenFileName(
        parent, core::L(QStringLiteral("editors.chooseTitle"), {{QStringLiteral("program"), programName(entry)}}), startIn);
    if (program.isEmpty())
        return false;
    pe::setChosenProgram(localFolder, entry.kind, program);
    return true;
}

void forgetProgram(const pe::Entry &entry, const QString &localFolder)
{
    pe::setChosenProgram(localFolder, entry.kind, QString());
}

void open(QWidget *parent, const pe::Entry &entry, const QString &root, const QString &localFolder)
{
    const QString program = programFor(entry, root, localFolder);
    const QString file = shownFile(entry, root);
    QString title;
    QString body;
    QString hub;
    if (program.isEmpty() && pe::needsProgram(entry)) {
        title = core::L(QStringLiteral("editors.missingTitle"), {{QStringLiteral("program"), programName(entry)}});
        if (entry.kind == QLatin1String("unity")) {
            hub = pe::unityHub(pe::thisSystem(), pe::thisComputer());
            body = core::L(entry.version.isEmpty() ? QStringLiteral("editors.missingUnityNoVersion") : QStringLiteral("editors.missingUnity"),
                           {{QStringLiteral("program"), programName(entry)}});
        } else {
            body = core::L(QStringLiteral("editors.missingBody"), {{QStringLiteral("program"), programName(entry)}});
        }
    } else if (!start(entry, root, program)) {
        title = core::L(QStringLiteral("editors.failedTitle"), {{QStringLiteral("file"), file}});
        body = program.isEmpty() ? core::L(QStringLiteral("editors.noProgramBody"), {{QStringLiteral("file"), file}})
                                 : core::L(QStringLiteral("editors.failedBody"), {{QStringLiteral("program"), QDir::toNativeSeparators(program)}});
    } else {
        return;
    }

    QMessageBox box(QMessageBox::Information, title, body, QMessageBox::NoButton, parent);
    QPushButton *choose = box.addButton(core::L(QStringLiteral("editors.choose")), QMessageBox::AcceptRole);
    QPushButton *openHub = hub.isEmpty() ? nullptr : box.addButton(core::L(QStringLiteral("editors.openUnityHub")), QMessageBox::ActionRole);
    box.addButton(core::L(QStringLiteral("editors.cancel")), QMessageBox::RejectRole);
    box.setDefaultButton(choose);
    box.exec();
    if (box.clickedButton() == choose) {
        if (chooseProgram(parent, entry, localFolder))
            open(parent, entry, root, localFolder);
    } else if (openHub && box.clickedButton() == openHub) {
        if (pe::thisSystem() == pe::System::Mac)
            QProcess::startDetached(QStringLiteral("/usr/bin/open"), {QStringLiteral("-a"), hub});
        else
            QProcess::startDetached(hub, {});
    }
}

} // namespace EditorLaunch

EditorLauncherButton::EditorLauncherButton(QWidget *parent)
    : QWidget(parent)
    , m_button(new SplitButton(QString(), core::L(QStringLiteral("editors.moreName")), this))
    , m_later(new QTimer(this))
{
    m_button->setVariant(PillButton::Variant::Secondary);
    // Small enough to sit inside the tab strip with room above and below, like the rail toggle beside it.
    m_button->setFont(themeFont(QStringLiteral("sm")));
    m_button->setFixedHeight(Theme::instance().size(QStringLiteral("controlSmall"), 24));
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_button);
    m_later->setSingleShot(true);
    m_later->setInterval(kSearchDelayMs);
    connect(m_later, &QTimer::timeout, this, &EditorLauncherButton::rescan);
    connect(m_button, &QPushButton::clicked, this, [this] {
        if (m_main)
            EditorLaunch::open(window(), *m_main, m_root, m_localFolder);
    });
    connect(m_button->menu(), &QMenu::aboutToShow, this, &EditorLauncherButton::fillMenu);
    hide();
}

void EditorLauncherButton::setBackend(core::IGitBackend *backend)
{
    if (m_backend == backend)
        return;
    if (m_backend)
        disconnect(m_backend->state(), nullptr, this, nullptr);
    m_backend = backend;
    m_entries.clear();
    m_main.reset();
    m_root.clear();
    ++m_search;
    hide();
    if (!backend)
        return;
    connect(backend->state(), &core::RepositoryState::opened, this, &EditorLauncherButton::rescan);
    // A switch, a sync or a save can bring or take away project files; search once things settle.
    connect(backend->state(), &core::RepositoryState::statusChanged, m_later, qOverload<>(&QTimer::start));
    rescan();
}

void EditorLauncherButton::rescan()
{
    if (!m_backend || !m_backend->state()->isOpen()) {
        hide();
        return;
    }
    const QString root = m_backend->state()->root();
    const QString localFolder = m_backend->state()->localFolder();
    const int search = ++m_search;
    auto *watcher = new QFutureWatcher<Found>(this);
    connect(watcher, &QFutureWatcher<Found>::finished, this, [this, watcher, search, root, localFolder] {
        watcher->deleteLater();
        if (search != m_search)
            return;
        m_root = root;
        m_localFolder = localFolder;
        const Found found = watcher->result();
        showFound(found.entries, found.chosen);
    });
    watcher->setFuture(QtConcurrent::run([root] { return searchProject(root); }));
}

void EditorLauncherButton::showFound(const QList<pe::Entry> &entries, const std::optional<QString> &chosen)
{
    m_entries = entries;
    m_main = pe::mainEntry(entries, chosen, m_root);
    if (!m_main) {
        hide();
        return;
    }
    m_button->setText(EditorLaunch::buttonText(*m_main));
    m_button->setIconName(EditorLaunch::iconName(*m_main));
    m_button->setToolTip(core::L(QStringLiteral("editors.buttonHint"),
                                 {{QStringLiteral("file"), shownFile(*m_main, m_root)}, {QStringLiteral("program"), EditorLaunch::programName(*m_main)}}));
    show();
}

void EditorLauncherButton::fillMenu()
{
    QMenu *menu = m_button->menu();
    menu->clear();
    if (!m_main)
        return;
    int listed = 0;
    for (const pe::Entry &entry : std::as_const(m_entries)) {
        if (entry == *m_main || listed == kMenuEntries)
            continue;
        ++listed;
        QAction *other = menu->addAction(themeIcon(EditorLaunch::iconName(entry)),
                                         core::L(QStringLiteral("editors.openOther"), {{QStringLiteral("file"), shownFile(entry, m_root)},
                                                                                       {QStringLiteral("program"), EditorLaunch::programName(entry)}}));
        connect(other, &QAction::triggered, this, [this, entry] { EditorLaunch::open(window(), entry, m_root, m_localFolder); });
    }
    if (listed > 0)
        menu->addSeparator();
    const pe::Entry main = *m_main;
    QAction *choose = menu->addAction(themeIcon(QStringLiteral("open-folder")),
                                      core::L(QStringLiteral("editors.chooseFor"), {{QStringLiteral("program"), EditorLaunch::programName(main)}}));
    connect(choose, &QAction::triggered, this, [this, main] { EditorLaunch::chooseProgram(window(), main, m_localFolder); });
    QAction *which = menu->addAction(themeIcon(QStringLiteral("settings")), core::L(QStringLiteral("editors.whichFile")));
    connect(which, &QAction::triggered, this, [this] {
        if (m_openSettings)
            m_openSettings();
        rescan();
    });
}

} // namespace gitease::ui
