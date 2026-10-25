#include "ui/widgets/FmodChangesView.h"

#include "core/fmod/StudioLink.h"
#include "core/i18n/Localization.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "core/preview/ShaderGraph.h"
#include "ui/OperationFeedback.h"
#include "ui/components/Buttons.h"
#include "ui/components/Labels.h"
#include "ui/components/Paint.h"
#include "ui/components/SettingsParts.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QDir>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>

namespace gitease::ui {
namespace {

/// How many lines a card lists before saying how many more there are.
constexpr int kDetailsShown = 30;

/// Whether the wording files have `key`.
bool hasWording(const QString &key)
{
    return core::Localization::instance().has(key);
}

/// A kind of thing or part as Studio names it ("Bus", "Multi instrument"); its own words when the
/// wording files don't name it.
QString classWords(const QString &className)
{
    return hasWording(QStringLiteral("fmod.class.") + className) ? core::L(QStringLiteral("fmod.class.%1").arg(className))
                                                                : core::ShaderGraphs::wordsOf(className);
}

/// A setting or relationship as Studio names it ("Volume", "Output").
QString settingWords(const QString &name)
{
    return hasWording(QStringLiteral("fmod.property.") + name) ? core::L(QStringLiteral("fmod.property.%1").arg(name))
                                                              : core::ShaderGraphs::wordsOf(name);
}

/// A value of the setting `name` as a person reads it, with its unit; empty is Studio's default,
/// or nothing at all for a link.
QString valueWords(const QString &name, const QString &value, bool link)
{
    if (value.isEmpty())
        return core::L(link ? QStringLiteral("fmod.nothing") : QStringLiteral("fmod.default"));
    if (link)
        return value;
    if (value == QLatin1StringView("true"))
        return core::L(QStringLiteral("fmod.on"));
    if (value == QLatin1StringView("false"))
        return core::L(QStringLiteral("fmod.off"));
    const QString shown = core::FmodProjects::valueText(value);
    return hasWording(QStringLiteral("fmod.unit.") + name) ? core::L(QStringLiteral("fmod.unit.%1").arg(name), {{QStringLiteral("value"), shown}})
                                                          : shown;
}

/// The icon a thing of class `className` is shown with.
QString thingIcon(const QString &className)
{
    if (className == QLatin1StringView("Event") || className == QLatin1StringView("AudioFile"))
        return QStringLiteral("file-audio");
    if (className.startsWith(QLatin1StringView("Mixer")) || className.startsWith(QLatin1StringView("Snapshot")))
        return QStringLiteral("volume");
    if (className == QLatin1StringView("Bank"))
        return QStringLiteral("file-archive");
    if (className.endsWith(QLatin1StringView("Folder")))
        return QStringLiteral("folder");
    return QStringLiteral("file");
}

/// What happened to a thing, as a change mark shows it.
core::ChangeKind markOf(const core::FmodThingChange &thing)
{
    switch (thing.kind) {
    case core::FmodThingChange::Kind::Added:
        return core::ChangeKind::New;
    case core::FmodThingChange::Kind::Removed:
        return core::ChangeKind::Deleted;
    case core::FmodThingChange::Kind::Changed:
        break;
    }
    return thing.details.isEmpty() && !thing.beforePath.isEmpty() ? core::ChangeKind::Renamed : core::ChangeKind::Modified;
}

/// A label holding the change mark `kind`, `size` across.
QLabel *markLabel(core::ChangeKind kind, int size, QWidget *parent)
{
    const qreal ratio = parent->devicePixelRatioF();
    QPixmap mark(QSize(size, size) * ratio);
    mark.setDevicePixelRatio(ratio);
    mark.fill(Qt::transparent);
    QPainter painter(&mark);
    paintStatusGlyph(painter, QRectF(0, 0, size, size), kind);
    painter.end();
    auto *label = new QLabel(parent);
    label->setPixmap(mark);
    label->setFixedSize(size, size);
    return label;
}

/// A wrapped label in the type size `font`, the text colour `colorToken`.
QLabel *textLabel(const QString &text, const QString &font, const QString &colorToken, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setFont(themeFont(font));
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QPalette palette = label->palette();
    palette.setColor(QPalette::WindowText, themeColor(colorToken));
    label->setPalette(palette);
    return label;
}

} // namespace

FmodChangesView::FmodChangesView(QWidget *parent)
    : QWidget(parent)
    , m_scroll(new QScrollArea(this))
    , m_content(new QWidget(m_scroll))
    , m_list(new QVBoxLayout(m_content))
    , m_summary(textLabel({}, QStringLiteral("sm"), QStringLiteral("color.text.muted"), m_content))
    , m_notBuilt(new Card(m_content))
    , m_notBuiltText(textLabel({}, QStringLiteral("sm"), QStringLiteral("color.text.primary"), m_notBuilt))
    , m_copyNotice(new Card(m_content))
    , m_noStudio(textLabel(core::L(QStringLiteral("fmod.play.noStudio")), QStringLiteral("sm"), QStringLiteral("color.text.muted"), m_content))
{
    auto *copyRow = new QHBoxLayout(m_copyNotice);
    const int copyPad = themeSpace(QStringLiteral("sm"));
    copyRow->setContentsMargins(copyPad, copyPad, copyPad, copyPad);
    copyRow->addWidget(textLabel(core::L(QStringLiteral("fmod.play.showingCopy")), QStringLiteral("sm"), QStringLiteral("color.text.primary"), m_copyNotice), 1);
    auto *back = new PillButton(core::L(QStringLiteral("fmod.play.backToMine")), PillButton::Variant::Secondary, m_copyNotice);
    copyRow->addWidget(back, 0, Qt::AlignVCenter);
    connect(back, &QPushButton::clicked, this, [this, back] {
        const QString own = core::StudioLink::instance().switchedAwayFrom();
        if (own.isEmpty())
            return;
        back->setEnabled(false);
        QPointer<PillButton> button(back);
        const QString copies = copiesFolder();
        core::StudioLink::instance().openProject(own, [button, copies](bool open) {
            if (open) {
                core::StudioLink::instance().setSwitchedAwayFrom({});
                core::StudioLink::instance().forgetCopies(copies);
            }
            if (button)
                button->setEnabled(true);
        });
    });
    connect(&core::StudioLink::instance(), &core::StudioLink::switchedChanged, this, &FmodChangesView::updateCopyNotice);
    m_copyNotice->hide();
    m_noStudio->hide();
    auto *warning = new QHBoxLayout(m_notBuilt);
    const int pad = themeSpace(QStringLiteral("sm"));
    warning->setContentsMargins(pad, pad, pad, pad);
    warning->setSpacing(themeSpace(QStringLiteral("xs")));
    auto *icon = new QLabel(m_notBuilt);
    const int iconSize = themeSize(QStringLiteral("icon.sm"), 16);
    icon->setPixmap(themeIconPixmap(QStringLiteral("warning"), iconSize, QStringLiteral("color.state.conflict")));
    warning->addWidget(icon, 0, Qt::AlignTop);
    warning->addWidget(m_notBuiltText, 1);
    m_notBuilt->hide();
    setAccessibleName(core::L(QStringLiteral("fmod.listName")));
    const int margin = themeSpace(QStringLiteral("md"));
    m_list->setContentsMargins(margin, themeSpace(QStringLiteral("sm")), margin, margin);
    m_list->setSpacing(themeSpace(QStringLiteral("sm")));
    m_list->addWidget(m_summary);
    m_list->addWidget(m_notBuilt);
    m_list->addWidget(m_copyNotice);
    m_list->addWidget(m_noStudio);
    m_list->addStretch(1);
    m_scroll->setWidget(m_content);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_scroll);
}

void FmodChangesView::setPlayback(core::IGitBackend *backend, const QString &projectFolder)
{
    m_backend = backend;
    m_projectFolder = projectFolder;
}

void FmodChangesView::showFiles(const core::FmodFiles &files, const QString &projectFolder, const QStringList &changedFiles)
{
    m_files = files;
    m_ownFspro.clear();
    if (!projectFolder.isEmpty()) {
        const QStringList found = QDir(projectFolder).entryList({QStringLiteral("*.fspro")}, QDir::Files);
        if (!found.isEmpty())
            m_ownFspro = QDir(projectFolder).filePath(found.first());
    }
    struct Result {
        core::FmodChanges changes;
        QStringList notBuilt;
    };
    const int generation = ++m_generation;
    QPointer<FmodChangesView> self(this);
    auto *watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcher<Result>::finished, this, [self, watcher, generation] {
        watcher->deleteLater();
        if (self && generation == self->m_generation)
            self->showChanges(watcher->result().changes, watcher->result().notBuilt);
    });
    watcher->setFuture(QtConcurrent::run([files, projectFolder, changedFiles] {
        Result result;
        const core::FmodProject now = core::FmodProjects::parse(files.now);
        result.changes = core::FmodProjects::compare(core::FmodProjects::parse(files.before), now);
        if (projectFolder.isEmpty())
            return result;
        // Only a team that keeps its built banks in the project needs to build them again.
        const QString built = core::FmodProjects::builtBanksFolder(now, projectFolder);
        QStringList folders{built};
        for (const QString &platform : core::FmodProjects::platformFolders(now))
            folders.append(built + QLatin1Char('/') + platform);
        const bool keepsBanks = std::any_of(folders.cbegin(), folders.cend(), [](const QString &folder) {
            return !QDir(folder).entryList({QStringLiteral("*.bank")}, QDir::Files).isEmpty();
        });
        if (!keepsBanks)
            return result;
        QStringList banks;
        for (const QString &file : changedFiles) {
            if (!core::FmodProjects::bankNameOfFile(file.section(QLatin1Char('/'), -1)).isEmpty())
                banks.append(file);
        }
        result.notBuilt = core::FmodProjects::banksNotBuilt(now, result.changes, banks);
        return result;
    }));
}

void FmodChangesView::showChanges(const core::FmodChanges &changes, const QStringList &notBuilt)
{
    // Everything between the lines at the top and the closing stretch is the last list's cards.
    constexpr int kFixedAbove = 4;
    while (m_list->count() > kFixedAbove + 1) {
        QLayoutItem *item = m_list->takeAt(kFixedAbove);
        delete item->widget();
        delete item;
    }
    QStringList summary;
    summary.append(changes.isEmpty() ? core::L(QStringLiteral("fmod.nothingChanged"))
                                     : core::Ln(QStringLiteral("fmod.summary"), int(changes.things.size())));
    if (!changes.unreadable.isEmpty())
        summary.append(core::Ln(QStringLiteral("fmod.unreadable"), int(changes.unreadable.size())));
    m_summary->setText(summary.join(QLatin1Char(' ')));
    m_notBuiltText->setText(core::Ln(QStringLiteral("fmod.notBuilt"), int(notBuilt.size()),
                                     {{QStringLiteral("banks"), notBuilt.join(QStringLiteral(", "))}}));
    m_notBuilt->setVisible(!notBuilt.isEmpty());
    const bool events = std::any_of(changes.things.cbegin(), changes.things.cend(),
                                    [](const core::FmodThingChange &thing) { return thing.className == QLatin1StringView("Event"); });
    m_noStudio->setVisible(m_backend && events && core::StudioLink::findStudio().isEmpty());
    updateCopyNotice();
    int at = kFixedAbove;
    for (const core::FmodThingChange &thing : changes.things)
        m_list->insertWidget(at++, thingCard(thing));
    m_scroll->verticalScrollBar()->setValue(0);
    emit shown();
}

QWidget *FmodChangesView::thingCard(const core::FmodThingChange &thing)
{
    auto *card = new Card(m_content);
    auto *layout = new QVBoxLayout(card);
    const int padding = themeSpace(QStringLiteral("sm"));
    layout->setContentsMargins(padding, padding, padding, padding);
    layout->setSpacing(themeSpace(QStringLiteral("xs")));

    auto *title = new QHBoxLayout;
    title->setSpacing(themeSpace(QStringLiteral("xs")));
    const int iconSize = themeSize(QStringLiteral("icon.sm"), 16);
    title->addWidget(markLabel(markOf(thing), iconSize, card));
    auto *icon = new QLabel(card);
    const QString iconName = thingIcon(thing.className);
    icon->setPixmap(themeIconPixmap(iconName, iconSize, kindColorToken(iconName)));
    title->addWidget(icon);
    QLabel *path = textLabel(thing.path, QStringLiteral("md"), QStringLiteral("color.text.primary"), card);
    QFont bold = path->font();
    bold.setWeight(QFont::DemiBold);
    path->setFont(bold);
    title->addWidget(path, 1);
    title->addWidget(textLabel(classWords(thing.className), QStringLiteral("sm"), QStringLiteral("color.text.muted"), card), 0, Qt::AlignTop);
    layout->addLayout(title);

    if (!thing.beforePath.isEmpty())
        layout->addWidget(textLabel(core::L(QStringLiteral("fmod.wasAt"), {{QStringLiteral("path"), thing.beforePath}}),
                                    QStringLiteral("sm"), QStringLiteral("color.text.muted"), card));
    if (thing.className == QLatin1StringView("Event") && m_backend && !core::StudioLink::findStudio().isEmpty())
        layout->addWidget(playRow(thing, card));
    const int shown = std::min<int>(kDetailsShown, int(thing.details.size()));
    for (int i = 0; i < shown; ++i)
        layout->addWidget(textLabel(detailText(thing.details.at(i)), QStringLiteral("sm"), QStringLiteral("color.text.primary"), card));
    if (thing.details.size() > shown)
        layout->addWidget(textLabel(core::Ln(QStringLiteral("fmod.more"), int(thing.details.size()) - shown),
                                    QStringLiteral("sm"), QStringLiteral("color.text.muted"), card));
    return card;
}

QWidget *FmodChangesView::playRow(const core::FmodThingChange &thing, QWidget *parent)
{
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("xs")));
    QLabel *status = textLabel({}, QStringLiteral("sm"), QStringLiteral("color.text.muted"), row);
    const auto addButton = [&](const QString &key, const QString &revision) {
        auto *button = new PillButton(core::L(key), PillButton::Variant::Secondary, row);
        button->setIconName(QStringLiteral("play"));
        layout->addWidget(button);
        const QString id = thing.id;
        connect(button, &QPushButton::clicked, this, [this, id, revision, status] { play(id, revision, status); });
    };
    const bool hasBefore = thing.kind != core::FmodThingChange::Kind::Added && !m_files.beforeRevision.isEmpty();
    const bool hasNow = thing.kind != core::FmodThingChange::Kind::Removed && (!m_files.nowRevision.isEmpty() || !m_ownFspro.isEmpty());
    if (hasBefore)
        addButton(QStringLiteral("fmod.play.before"), m_files.beforeRevision);
    if (hasNow)
        addButton(QStringLiteral("fmod.play.now"), m_files.nowRevision);
    auto *stop = new IconButton(QStringLiteral("stop"), core::L(QStringLiteral("fmod.play.stop")), row);
    const QString id = thing.id;
    connect(stop, &QToolButton::clicked, this, [id, status] {
        core::StudioLink::instance().run(core::StudioLink::stopScript(id), [](const core::StudioReply &) {});
        status->clear();
    });
    layout->addWidget(stop);
    layout->addWidget(status, 1);
    row->setVisible(hasBefore || hasNow);
    return row;
}

void FmodChangesView::play(const QString &eventId, const QString &revision, QLabel *status)
{
    QPointer<QLabel> shown(status);
    const auto say = [shown](const QString &key) {
        if (shown)
            shown->setText(core::L(key));
    };
    core::StudioLink &studio = core::StudioLink::instance();
    const QString copies = copiesFolder();
    QLabel *shownLabel = status;
    const auto playIn = [say, eventId, copies, shownLabel](const QString &fspro, const QString &switchedFrom) {
        if (fspro.isEmpty()) {
            say(QStringLiteral("fmod.play.noProject"));
            return;
        }
        say(QStringLiteral("fmod.play.opening"));
        // Still opening after a few seconds: FMOD Studio is most likely asking about saving.
        auto *waiting = new QTimer(shownLabel);
        waiting->setSingleShot(true);
        QObject::connect(waiting, &QTimer::timeout, waiting, [say, label = shownLabel] {
            if (label && label->text() == core::L(QStringLiteral("fmod.play.opening")))
                say(QStringLiteral("fmod.play.answerStudio"));
        });
        waiting->start(6000);
        core::StudioLink::instance().play(fspro, eventId, [say, switchedFrom, copies](const core::StudioReply &reply) {
            if (!reply.ok) {
                say(reply.text == QLatin1StringView("missing") ? QStringLiteral("fmod.play.missing") : QStringLiteral("fmod.play.noAnswer"));
                return;
            }
            // Back on the person's own project: the copies are no longer needed.
            if (switchedFrom.isEmpty() && !core::StudioLink::instance().switchedAwayFrom().isEmpty())
                core::StudioLink::instance().forgetCopies(copies);
            core::StudioLink::instance().setSwitchedAwayFrom(switchedFrom);
            say(QStringLiteral("fmod.play.playing"));
        });
    };
    if (revision.isEmpty()) {
        playIn(m_ownFspro, {});
        return;
    }
    // An older copy takes the person's project out of Studio: say so first, once.
    if (studio.switchedAwayFrom().isEmpty()) {
        QMessageBox box(QMessageBox::Information, core::L(QStringLiteral("fmod.play.switchWindow")),
                        core::L(QStringLiteral("fmod.play.switchQuestion")), QMessageBox::Cancel, this);
        box.setInformativeText(core::L(QStringLiteral("fmod.play.switchInfo")));
        QPushButton *go = box.addButton(core::L(QStringLiteral("fmod.play.switchConfirm")), QMessageBox::AcceptRole);
        box.setDefaultButton(go);
        box.exec();
        if (box.clickedButton() != go)
            return;
    }
    const QString own = studio.switchedAwayFrom().isEmpty() ? m_ownFspro : studio.switchedAwayFrom();
    say(QStringLiteral("fmod.play.copying"));
    onFinished(this, m_backend->copyFmodProject(m_projectFolder, revision, [playIn, own](const QString &fspro) { playIn(fspro, own); }), {},
               [say](const core::UserFacingError &error) {
                   if (error.isError())
                       say(QStringLiteral("fmod.play.noCopy"));
               });
}

QString FmodChangesView::copiesFolder() const
{
    return m_backend ? QDir(m_backend->state()->localFolder()).filePath(QStringLiteral("fmod")) : QString();
}

void FmodChangesView::updateCopyNotice()
{
    m_copyNotice->setVisible(!core::StudioLink::instance().switchedAwayFrom().isEmpty());
}

QString FmodChangesView::partText(const core::FmodPart &part)
{
    const QString name = part.name.isEmpty() ? classWords(part.className) : part.name;
    if (part.about.isEmpty())
        return name;
    return core::L(QStringLiteral("fmod.partAbout"), {{QStringLiteral("part"), name}, {QStringLiteral("about"), settingWords(part.about)}});
}

QString FmodChangesView::detailText(const core::FmodDetail &detail)
{
    const QString part = detail.part.className.isEmpty() ? QString() : partText(detail.part);
    const QString name = settingWords(detail.name);
    QString change;
    switch (detail.what) {
    case core::FmodDetail::What::Setting:
        change = core::L(QStringLiteral("fmod.detail.setting"),
                         {{QStringLiteral("name"), name},
                          {QStringLiteral("before"), valueWords(detail.name, detail.before, detail.link)},
                          {QStringLiteral("now"), valueWords(detail.name, detail.now, detail.link)}});
        break;
    case core::FmodDetail::What::PartAdded:
        change = core::L(QStringLiteral("fmod.detail.added"), {{QStringLiteral("part"), part}});
        break;
    case core::FmodDetail::What::PartRemoved:
        change = core::L(QStringLiteral("fmod.detail.removed"), {{QStringLiteral("part"), part}});
        break;
    case core::FmodDetail::What::LinkAdded:
        change = core::L(QStringLiteral("fmod.detail.linkAdded"), {{QStringLiteral("name"), name}, {QStringLiteral("target"), detail.now}});
        break;
    case core::FmodDetail::What::LinkRemoved:
        change = core::L(QStringLiteral("fmod.detail.linkRemoved"), {{QStringLiteral("name"), name}, {QStringLiteral("target"), detail.before}});
        break;
    case core::FmodDetail::What::Reordered:
        change = core::L(QStringLiteral("fmod.detail.reordered"), {{QStringLiteral("name"), name}});
        break;
    case core::FmodDetail::What::Renamed:
        change = core::L(QStringLiteral("fmod.detail.renamed"), {{QStringLiteral("before"), detail.before}, {QStringLiteral("now"), detail.now}});
        break;
    }

    // The parts it sits in come first; an added, removed or renamed part names itself in the change.
    QStringList where;
    for (const core::FmodPart &each : detail.where)
        where.append(partText(each));
    const bool namesItself = detail.what == core::FmodDetail::What::PartAdded || detail.what == core::FmodDetail::What::PartRemoved;
    if (!part.isEmpty() && !namesItself)
        where.append(part);
    if (where.isEmpty())
        return change;
    return core::L(QStringLiteral("fmod.inPart"),
                   {{QStringLiteral("where"), where.join(core::L(QStringLiteral("fmod.partSeparator")))}, {QStringLiteral("change"), change}});
}

} // namespace gitease::ui
