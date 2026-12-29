#include "ui/theme/Icons.h"
#include "ui/components/Paint.h"
#include "ui/components/ProjectBadge.h"
#include "ui/dialogs/ProjectSettingsDialog.h"

#include "ui/dialogs/CapybaraDialog.h"

#include "core/local/ProjectConfig.h"
#include "core/local/SharedRecords.h"
#include "core/fs/PathUtils.h"
#include "core/i18n/Localization.h"
#include "core/lfs/LargeFileTypes.h"
#include "core/model/LargeFileSetup.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/OperationFeedback.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/components/PanelSurface.h"
#include "ui/components/SettingsParts.h"
#include "ui/dialogs/AddServerDialog.h"
#include "ui/dialogs/ErrorDialog.h"
#include "ui/shell/EditorLauncher.h"
#include "ui/shell/Profile.h"
#include "ui/shell/RailNav.h"
#include "ui/theme/Theme.h"

#include <QSignalBlocker>
#include <QFileDialog>
#include <QStyledItemDelegate>
#include <QDir>
#include <QToolButton>
#include <QPainter>
#include <QBuffer>
#include <QListWidget>
#include <QButtonGroup>
#include <QDialogButtonBox>
#include <QFile>
#include <QHBoxLayout>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QLocale>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// The width of the list of pages on the left, as in Settings. A window size, not a token.
constexpr int kSidebarWidth = 230;
/// The side a capybara made for the project is kept at, in pixels.
constexpr int kCapybaraPictureSide = 256;

/// The key a rule's count is kept under: which list, which line.
QString ruleKey(const QString &listPath, int line)
{
    return listPath + QLatin1Char(':') + QString::number(line);
}

/// The project's top list of what to leave out, as it is on disk now.
QByteArray readTopList(const QString &root)
{
    QFile file(core::PathUtils::absolutePath(root, QStringLiteral(".gitignore")));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

/// Draws a choice in the project icon grid: its icon centred, a white outline round the chosen one.
class ChoiceOutlineDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRectF cell = QRectF(option.rect).adjusted(3, 3, -3, -3);
        const qreal radius = Theme::instance().radius(QStringLiteral("md"));
        if (option.state.testFlag(QStyle::State_MouseOver) && !option.state.testFlag(QStyle::State_Selected)) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(themeColor(QStringLiteral("color.bg.hover")));
            painter->drawRoundedRect(cell, radius, radius);
        }
        const QSize side = option.decorationSize;
        const QRect place(option.rect.center().x() - side.width() / 2, option.rect.center().y() - side.height() / 2, side.width(), side.height());
        index.data(Qt::DecorationRole).value<QIcon>().paint(painter, place);
        if (option.state.testFlag(QStyle::State_Selected)) {
            painter->setPen(QPen(themeColor(QStringLiteral("color.text.primary")), 1.5));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(cell, radius, radius);
        }
        painter->restore();
    }
};

/// A colour swatch: the colour in a rounded square, a white outline round it while chosen.
QIcon swatchIcon(const QColor &colour, int side, qreal ratio)
{
    QIcon icon;
    for (const bool chosen : {false, true}) {
        QPixmap fill(QSize(side, side) * ratio);
        fill.setDevicePixelRatio(ratio);
        fill.fill(Qt::transparent);
        QPainter painter(&fill);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(colour);
        painter.drawPath(avatarShape(QRectF(4, 4, side - 8, side - 8)));
        if (chosen) {
            painter.setPen(QPen(themeColor(QStringLiteral("color.text.primary")), 1.5));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(avatarShape(QRectF(1, 1, side - 2, side - 2)));
        }
        painter.end();
        icon.addPixmap(fill, QIcon::Normal, chosen ? QIcon::On : QIcon::Off);
    }
    return icon;
}

} // namespace

ProjectSettingsDialog::ProjectSettingsDialog(core::IGitBackend &backend, bool advanced, Actions actions, QWidget *parent)
    : QDialog(parent)
    , m_backend(backend)
    , m_actions(std::move(actions))
    , m_nav(new RailNav(this))
    , m_pages(new QStackedWidget(this))
{
    setWindowTitle(core::L(QStringLiteral("projectSettings.windowTitle")));
    buildLookPage();

    // ---- Files left out ----
    QVBoxLayout *leftOut = addPage(core::L(QStringLiteral("projectSettings.leftOutTitle")),
                                   core::L(QStringLiteral("projectSettings.leftOutIntro")), QStringLiteral("eye-off"));
    auto *addCard = new SettingsCard(this);
    auto *addRows = new QVBoxLayout(addCard);
    addRows->setContentsMargins(0, 0, 0, 0);
    m_newRule = new QLineEdit(addCard);
    m_newRule->setPlaceholderText(core::L(QStringLiteral("projectSettings.addPlaceholder")));
    m_newRule->setFont(themeMonoFont(QStringLiteral("md")));
    m_addRule = new PillButton(core::L(QStringLiteral("projectSettings.addButton")), PillButton::Variant::Secondary, addCard);
    m_addRule->setIconName(QStringLiteral("eye-off"));
    m_addRule->setEnabled(false);
    auto *addControl = new QWidget(addCard);
    auto *addLine = new QHBoxLayout(addControl);
    addLine->setContentsMargins(0, 0, 0, 0);
    addLine->setSpacing(themeSpace(QStringLiteral("sm")));
    addLine->addWidget(m_newRule, 1);
    addLine->addWidget(m_addRule);
    addControl->setMinimumWidth(320);
    addRows->addWidget(makeSettingsRow(addCard, core::L(QStringLiteral("projectSettings.addLabel")),
                                       core::L(QStringLiteral("projectSettings.addHint")), addControl));
    connect(m_newRule, &QLineEdit::textChanged, this, [this](const QString &text) { m_addRule->setEnabled(!text.trimmed().isEmpty()); });
    const auto addRule = [this] {
        const QString line = m_newRule->text().trimmed();
        if (line.isEmpty())
            return;
        m_newRule->clear();
        runListChange(m_backend.ignorePath(line, false));
    };
    connect(m_addRule, &QPushButton::clicked, this, addRule);
    connect(m_newRule, &QLineEdit::returnPressed, this, addRule);
    leftOut->addWidget(addCard);

    auto *rulesHeading = new QLabel(core::L(QStringLiteral("projectSettings.rulesHeading")), this);
    QFont headingFont = themeFont(QStringLiteral("lg"));
    headingFont.setBold(true);
    rulesHeading->setFont(headingFont);
    leftOut->addSpacing(themeSpace(QStringLiteral("sm")));
    leftOut->addWidget(rulesHeading);
    m_rules = new SettingsCard(this);
    m_rulesLayout = new QVBoxLayout(m_rules);
    m_rulesLayout->setContentsMargins(0, 0, 0, 0);
    m_rulesLayout->setSpacing(0);
    leftOut->addWidget(m_rules);
    if (advanced) {
        leftOut->addWidget(makeAsTextCard(QStringLiteral(".gitignore"), core::L(QStringLiteral("projectSettings.editAsTextHint")),
                                          [this] { editAsText(); }));
    }

    // ---- Big files ----
    QVBoxLayout *bigFiles = addPage(core::L(QStringLiteral("projectSettings.bigFilesTitle")),
                                    core::L(QStringLiteral("projectSettings.bigFilesIntro")), QStringLiteral("big-file"));
    auto *bigCard = new SettingsCard(this);
    auto *bigRows = new QVBoxLayout(bigCard);
    bigRows->setContentsMargins(0, 0, 0, 0);
    auto *chooseKinds = new PillButton(core::L(QStringLiteral("projectSettings.bigFilesButton")), PillButton::Variant::Secondary, bigCard);
    connect(chooseKinds, &QPushButton::clicked, this, [this] {
        if (m_actions.bigFiles)
            m_actions.bigFiles();
        reloadKinds(); // the usual kinds may have changed
    });
    bigRows->addWidget(makeSettingsRow(bigCard, core::L(QStringLiteral("projectSettings.bigFilesLabel")),
                                       core::L(QStringLiteral("projectSettings.bigFilesHint")), chooseKinds));
    // A kind of the project's own, typed the way a file to leave out is: an ending, a name or a folder.
    m_newKind = new QLineEdit(bigCard);
    m_newKind->setPlaceholderText(core::L(QStringLiteral("projectSettings.kindPlaceholder")));
    m_newKind->setFont(themeMonoFont(QStringLiteral("md")));
    m_addKind = new PillButton(core::L(QStringLiteral("projectSettings.kindAddButton")), PillButton::Variant::Secondary, bigCard);
    m_addKind->setIconName(QStringLiteral("big-file"));
    m_addKind->setEnabled(false);
    auto *kindControl = new QWidget(bigCard);
    auto *kindLine = new QHBoxLayout(kindControl);
    kindLine->setContentsMargins(0, 0, 0, 0);
    kindLine->setSpacing(themeSpace(QStringLiteral("sm")));
    kindLine->addWidget(m_newKind, 1);
    kindLine->addWidget(m_addKind);
    kindControl->setMinimumWidth(320);
    bigRows->addWidget(makeSettingsRow(bigCard, core::L(QStringLiteral("projectSettings.kindAddLabel")),
                                       core::L(QStringLiteral("projectSettings.kindAddHint")), kindControl));
    connect(m_newKind, &QLineEdit::textChanged, this, [this](const QString &text) {
        m_addKind->setEnabled(!core::LargeFileTypes::patternFor(text).isEmpty());
    });
    const auto addKind = [this] {
        const QString pattern = core::LargeFileTypes::patternFor(m_newKind->text());
        if (pattern.isEmpty())
            return;
        m_newKind->clear();
        runKindChange(m_backend.setLargeFileTypes(QStringList{pattern}));
    };
    connect(m_addKind, &QPushButton::clicked, this, addKind);
    connect(m_newKind, &QLineEdit::returnPressed, this, addKind);
    // How much room the big files take, and clearing the older ones (docs/17 TA-2).
    auto *spaceControl = new QWidget(bigCard);
    auto *spaceLine = new QHBoxLayout(spaceControl);
    spaceLine->setContentsMargins(0, 0, 0, 0);
    spaceLine->setSpacing(themeSpace(QStringLiteral("sm")));
    m_space = mutedLabel(core::L(QStringLiteral("projectSettings.spaceMeasuring")), QStringLiteral("md"), spaceControl);
    m_freeSpace = new PillButton(core::L(QStringLiteral("projectSettings.freeUpSpace")), PillButton::Variant::Secondary, spaceControl);
    m_freeSpace->setIconName(QStringLiteral("big-file"));
    m_freeSpace->setEnabled(false);
    connect(m_freeSpace, &QPushButton::clicked, this, &ProjectSettingsDialog::freeUpSpace);
    spaceLine->addWidget(m_space);
    spaceLine->addWidget(m_freeSpace);
    bigRows->addWidget(makeSettingsRow(bigCard, core::L(QStringLiteral("projectSettings.spaceLabel")),
                                       core::Ln(QStringLiteral("projectSettings.spaceHint"), m_actions.bigFileKeepDays), spaceControl));
    bigFiles->addWidget(bigCard);
    m_presetKinds = mutedLabel(QString(), QStringLiteral("md"), this);
    m_presetKinds->setWordWrap(true);
    m_presetKinds->hide();
    bigFiles->addWidget(m_presetKinds);
    buildAutoReserveCard(bigFiles, headingFont);

    auto *kindsHeading = new QLabel(core::L(QStringLiteral("projectSettings.kindsHeading")), this);
    kindsHeading->setFont(headingFont);
    bigFiles->addSpacing(themeSpace(QStringLiteral("sm")));
    bigFiles->addWidget(kindsHeading);
    m_kinds = new SettingsCard(this);
    m_kindsLayout = new QVBoxLayout(m_kinds);
    m_kindsLayout->setContentsMargins(0, 0, 0, 0);
    m_kindsLayout->setSpacing(0);
    bigFiles->addWidget(m_kinds);
    if (advanced) {
        bigFiles->addWidget(makeAsTextCard(QStringLiteral(".gitattributes"), core::L(QStringLiteral("projectSettings.editKindsAsTextHint")),
                                           [this] { editKindsAsText(); }));
    }
    reloadKinds();
    reloadSpace();

    // ---- Tags and conventions ----
    QVBoxLayout *tags = addPage(core::L(QStringLiteral("projectSettings.tagsTitle")),
                                core::L(QStringLiteral("projectSettings.tagsIntro")), QStringLiteral("tag"));
    auto *tagCard = new SettingsCard(this);
    auto *tagRows = new QVBoxLayout(tagCard);
    tagRows->setContentsMargins(0, 0, 0, 0);
    tagRows->setSpacing(0);
    // Conventions and tags each have a row and an editor of their own.
    const auto listsRow = [this, tagCard, tagRows](bool conventions, const QString &iconName, const QString &label, const QString &hint) {
        auto *edit = new PillButton(core::L(QStringLiteral("projectSettings.tagsButton")), PillButton::Variant::Secondary, tagCard);
        edit->setIconName(iconName);
        connect(edit, &QPushButton::clicked, this, [this, conventions] {
            if (m_actions.tagLists)
                m_actions.tagLists(conventions);
        });
        tagRows->addWidget(makeSettingsRow(tagCard, label, hint, edit));
    };
    listsRow(true, QStringLiteral("rename"), core::L(QStringLiteral("projectSettings.conventionsLabel")),
             core::L(QStringLiteral("projectSettings.conventionsHint")));
    listsRow(false, QStringLiteral("tag"), core::L(QStringLiteral("projectSettings.tagsLabel")), core::L(QStringLiteral("projectSettings.tagsHint")));
    tags->addWidget(tagCard);

    // ---- Servers (docs/14) ----
    QVBoxLayout *servers = addPage(core::L(QStringLiteral("servers.title")), core::L(QStringLiteral("servers.intro")), QStringLiteral("server"));
    m_servers = new SettingsCard(this);
    m_serversLayout = new QVBoxLayout(m_servers);
    m_serversLayout->setContentsMargins(0, 0, 0, 0);
    m_serversLayout->setSpacing(0);
    servers->addWidget(m_servers);
    auto *addServer = new PillButton(core::L(QStringLiteral("servers.addMore")), PillButton::Variant::Secondary, this);
    addServer->setIconName(QStringLiteral("add"));
    addServer->setToolTip(core::L(QStringLiteral("servers.addHint")));
    connect(addServer, &QPushButton::clicked, this, &ProjectSettingsDialog::addServer);
    servers->addWidget(addServer, 0, Qt::AlignLeft);
    buildOtherVersionsCard(servers, headingFont);
    m_serversPage = m_pages->count() - 1;

    buildEditorPage();

    // ---- The frame: pages on the left, the chosen one on the right, Close at the bottom ----
    const int gutter = themeSpace(QStringLiteral("lg"));
    m_nav->setCompact(true);
    m_nav->setAccessibleName(core::L(QStringLiteral("projectSettings.pages")));
    m_nav->setCurrentIndex(0);
    connect(m_nav, &RailNav::currentChanged, m_pages, &QStackedWidget::setCurrentIndex);
    auto *sidebar = new PanelSurface(QStringLiteral("color.bg.panel"), Qt::RightEdge, this);
    sidebar->setFixedWidth(kSidebarWidth);
    auto *sideLayout = new QVBoxLayout(sidebar);
    sideLayout->setContentsMargins(gutter, gutter, gutter, gutter);
    sideLayout->addWidget(m_nav);
    sideLayout->addStretch(1);

    auto *close = new PillButton(core::L(QStringLiteral("projectSettings.close")), PillButton::Variant::Primary, this);
    close->setDefault(false);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    auto *footer = new QHBoxLayout;
    footer->setContentsMargins(gutter, gutter, gutter, gutter);
    footer->addStretch(1);
    footer->addWidget(close);
    auto *content = new QVBoxLayout;
    content->setContentsMargins(0, 0, 0, 0);
    content->addWidget(m_pages, 1);
    content->addLayout(footer);
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(sidebar);
    layout->addLayout(content, 1);
    setMinimumSize(760, 500);
    resize(900, 620);

    reloadRules();
    reloadServers();
}

void ProjectSettingsDialog::showServersPage()
{
    m_nav->setCurrentIndex(m_serversPage);
}

void ProjectSettingsDialog::showPage(Page page)
{
    if (page == Page::Servers)
        m_nav->setCurrentIndex(m_serversPage);
    else if (page == Page::Editor)
        m_nav->setCurrentIndex(m_editorPage);
}

void ProjectSettingsDialog::buildEditorPage()
{
    QVBoxLayout *page = addPage(core::L(QStringLiteral("projectSettings.editorTitle")), core::L(QStringLiteral("projectSettings.editorIntro")),
                                QStringLiteral("external-link"));
    m_editorPage = m_pages->count() - 1;
    const QFont headingFont = themeFont(QStringLiteral("lg"));
    const auto addCard = [this, page, &headingFont](const QString &heading, SettingsCard *&card, QVBoxLayout *&rows) {
        auto *title = new QLabel(heading, this);
        title->setFont(headingFont);
        page->addWidget(title);
        card = new SettingsCard(this);
        rows = new QVBoxLayout(card);
        rows->setContentsMargins(0, 0, 0, 0);
        rows->setSpacing(0);
        page->addWidget(card);
        page->addSpacing(themeSpace(QStringLiteral("sm")));
    };
    addCard(core::L(QStringLiteral("projectSettings.editorFileHeading")), m_editorFiles, m_editorFilesLayout);
    addCard(core::L(QStringLiteral("projectSettings.editorProgramHeading")), m_editorProgram, m_editorProgramLayout);
    reloadEditor();
}

void ProjectSettingsDialog::reloadEditor()
{
    for (QVBoxLayout *rows : {m_editorFilesLayout, m_editorProgramLayout}) {
        while (QLayoutItem *item = rows->takeAt(0)) {
            delete item->widget();
            delete item;
        }
    }
    m_editorFilesLayout->addWidget(
        makeSettingsRow(m_editorFiles, core::L(QStringLiteral("projectSettings.editorSearching")), QString(), new QWidget(m_editorFiles)));
    m_editorProgram->hide();
    const QString root = m_backend.state()->root();
    const int reload = ++m_editorReload;
    QPointer<ProjectSettingsDialog> self(this);
    auto *watcher = new QFutureWatcher<QList<core::ProjectEditors::Entry>>(this);
    connect(watcher, &QFutureWatcher<QList<core::ProjectEditors::Entry>>::finished, this, [self, watcher, reload, root] {
        watcher->deleteLater();
        if (!self || reload != self->m_editorReload)
            return;
        QFile config(core::SharedRecords::settingsFile(root, QStringLiteral("config.json")));
        const std::optional<QString> chosen = config.open(QIODevice::ReadOnly) ? core::ProjectConfig::mainFile(config.readAll()) : std::nullopt;
        self->showEditor(watcher->result(), chosen);
    });
    watcher->setFuture(QtConcurrent::run([root] { return core::ProjectEditors::find(root); }));
}

void ProjectSettingsDialog::buildAutoReserveCard(QVBoxLayout *page, const QFont &headingFont)
{
    QFile config(core::SharedRecords::settingsFile(m_backend.state()->root(), QStringLiteral("config.json")));
    const core::ProjectConfig::AutoReserve chosen = core::ProjectConfig::autoReserve(config.open(QIODevice::ReadOnly) ? config.readAll() : QByteArray());

    auto *heading = new QLabel(core::L(QStringLiteral("projectSettings.autoReserveHeading")), this);
    heading->setFont(headingFont);
    page->addSpacing(themeSpace(QStringLiteral("sm")));
    page->addWidget(heading);
    auto *card = new SettingsCard(this);
    auto *rows = new QVBoxLayout(card);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(0);

    m_savedAutoReserve = chosen;
    m_autoReserveOn = new Switch(card);
    m_autoReserveOn->setChecked(chosen.enabled);
    rows->addWidget(makeSettingsRow(card, core::L(QStringLiteral("projectSettings.autoReserve")),
                                    core::L(QStringLiteral("projectSettings.autoReserveHint")), m_autoReserveOn));
    m_autoReserveText = new Switch(card);
    m_autoReserveText->setChecked(chosen.textKinds);
    rows->addWidget(makeSettingsRow(card, core::L(QStringLiteral("projectSettings.autoReserveText")),
                                    core::L(QStringLiteral("projectSettings.autoReserveTextHint")), m_autoReserveText));
    const auto listEdit = [card](const QStringList &values, const QString &placeholder) {
        auto *edit = new QLineEdit(values.join(QStringLiteral(", ")), card);
        edit->setPlaceholderText(placeholder);
        edit->setFont(themeMonoFont(QStringLiteral("md")));
        edit->setMinimumWidth(260);
        return edit;
    };
    m_autoReserveVersions = listEdit(chosen.offVersions, core::L(QStringLiteral("projectSettings.autoReserveVersionsPlaceholder")));
    rows->addWidget(makeSettingsRow(card, core::L(QStringLiteral("projectSettings.autoReserveVersions")),
                                    core::L(QStringLiteral("projectSettings.autoReserveVersionsHint")), m_autoReserveVersions));
    m_autoReserveFolders = listEdit(chosen.skippedFolders, core::L(QStringLiteral("projectSettings.autoReserveFoldersPlaceholder")));
    rows->addWidget(makeSettingsRow(card, core::L(QStringLiteral("projectSettings.autoReserveFolders")),
                                    core::L(QStringLiteral("projectSettings.autoReserveFoldersHint")), m_autoReserveFolders));
    page->addWidget(card);

    const auto enable = [this] {
        const bool on = m_autoReserveOn->isChecked();
        m_autoReserveText->setEnabled(on);
        m_autoReserveVersions->setEnabled(on);
        m_autoReserveFolders->setEnabled(on);
    };
    enable();
    connect(m_autoReserveOn, &QAbstractButton::toggled, this, [this, enable] {
        enable();
        saveAutoReserve();
    });
    connect(m_autoReserveText, &QAbstractButton::toggled, this, &ProjectSettingsDialog::saveAutoReserve);
    connect(m_autoReserveVersions, &QLineEdit::editingFinished, this, &ProjectSettingsDialog::saveAutoReserve);
    connect(m_autoReserveFolders, &QLineEdit::editingFinished, this, &ProjectSettingsDialog::saveAutoReserve);
}

void ProjectSettingsDialog::saveAutoReserve()
{
    // A list is typed with commas between its parts: "release/*, hotfix/*".
    const auto listOf = [](const QString &text) {
        QStringList values;
        for (const QString &part : text.split(QLatin1Char(','))) {
            const QString value = part.trimmed();
            if (!value.isEmpty() && !values.contains(value))
                values.append(value);
        }
        return values;
    };
    core::ProjectConfig::AutoReserve settings;
    settings.enabled = m_autoReserveOn->isChecked();
    settings.textKinds = m_autoReserveText->isChecked();
    settings.offVersions = listOf(m_autoReserveVersions->text());
    settings.skippedFolders = listOf(m_autoReserveFolders->text());
    if (settings == m_savedAutoReserve)
        return; // leaving a box without changing it
    m_savedAutoReserve = settings;
    whenSucceeded(this, m_backend.saveAutoReserve(settings), [] {});
}

void ProjectSettingsDialog::buildOtherVersionsCard(QVBoxLayout *page, const QFont &headingFont)
{
    QFile config(core::SharedRecords::settingsFile(m_backend.state()->root(), QStringLiteral("config.json")));
    const core::ProjectConfig::OtherVersions chosen = core::ProjectConfig::otherVersions(config.open(QIODevice::ReadOnly) ? config.readAll() : QByteArray());

    auto *heading = new QLabel(core::L(QStringLiteral("projectSettings.otherVersionsHeading")), this);
    heading->setFont(headingFont);
    page->addSpacing(themeSpace(QStringLiteral("sm")));
    page->addWidget(heading);
    auto *card = new SettingsCard(this);
    auto *rows = new QVBoxLayout(card);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(0);

    m_savedOtherVersions = chosen;
    m_otherVersionsOn = new Switch(card);
    m_otherVersionsOn->setChecked(chosen.enabled);
    rows->addWidget(makeSettingsRow(card, core::L(QStringLiteral("projectSettings.otherVersions")),
                                    core::L(QStringLiteral("projectSettings.otherVersionsHint")), m_otherVersionsOn));
    m_otherVersionsDays = new QSpinBox(card);
    m_otherVersionsDays->setRange(1, core::ProjectConfig::kOtherVersionsMaxDays);
    m_otherVersionsDays->setValue(chosen.days);
    m_otherVersionsDays->setSuffix(core::L(QStringLiteral("projectSettings.otherVersionsDaysSuffix")));
    m_otherVersionsDays->setFixedWidth(120);
    rows->addWidget(makeSettingsRow(card, core::L(QStringLiteral("projectSettings.otherVersionsDays")),
                                    core::L(QStringLiteral("projectSettings.otherVersionsDaysHint")), m_otherVersionsDays));
    m_otherVersionsSkipped = new QLineEdit(chosen.skippedVersions.join(QStringLiteral(", ")), card);
    m_otherVersionsSkipped->setPlaceholderText(core::L(QStringLiteral("projectSettings.autoReserveVersionsPlaceholder")));
    m_otherVersionsSkipped->setFont(themeMonoFont(QStringLiteral("md")));
    m_otherVersionsSkipped->setMinimumWidth(260);
    rows->addWidget(makeSettingsRow(card, core::L(QStringLiteral("projectSettings.otherVersionsSkipped")),
                                    core::L(QStringLiteral("projectSettings.autoReserveVersionsHint")), m_otherVersionsSkipped));
    page->addWidget(card);

    const auto enable = [this] {
        const bool on = m_otherVersionsOn->isChecked();
        m_otherVersionsDays->setEnabled(on);
        m_otherVersionsSkipped->setEnabled(on);
    };
    enable();
    connect(m_otherVersionsOn, &QAbstractButton::toggled, this, [this, enable] {
        enable();
        saveOtherVersions();
    });
    connect(m_otherVersionsDays, &QSpinBox::editingFinished, this, &ProjectSettingsDialog::saveOtherVersions);
    connect(m_otherVersionsSkipped, &QLineEdit::editingFinished, this, &ProjectSettingsDialog::saveOtherVersions);
}

void ProjectSettingsDialog::saveOtherVersions()
{
    core::ProjectConfig::OtherVersions settings;
    settings.enabled = m_otherVersionsOn->isChecked();
    settings.days = m_otherVersionsDays->value();
    for (const QString &part : m_otherVersionsSkipped->text().split(QLatin1Char(','))) {
        const QString value = part.trimmed();
        if (!value.isEmpty() && !settings.skippedVersions.contains(value))
            settings.skippedVersions.append(value);
    }
    if (settings == m_savedOtherVersions)
        return; // leaving a box without changing it
    m_savedOtherVersions = settings;
    whenSucceeded(this, m_backend.saveOtherVersions(settings), [] {});
}

void ProjectSettingsDialog::showEditor(const QList<core::ProjectEditors::Entry> &entries, const std::optional<QString> &chosen)
{
    while (QLayoutItem *item = m_editorFilesLayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const QString root = m_backend.state()->root();
    const QString localFolder = m_backend.state()->localFolder();
    const std::optional<core::ProjectEditors::Entry> main = core::ProjectEditors::mainEntry(entries, chosen, root);
    QList<core::ProjectEditors::Entry> rows = entries;
    if (main && !rows.contains(*main))
        rows.prepend(*main); // a file chosen by hand that no kind knows
    const auto saveMain = [this](const std::optional<QString> &path) {
        whenSucceeded(this, m_backend.saveMainFile(path), [this] { reloadEditor(); });
    };
    for (const core::ProjectEditors::Entry &entry : std::as_const(rows)) {
        const bool isMain = main && entry == *main;
        const QString file = entry.path.isEmpty() ? QFileInfo(root).fileName() : entry.path;
        QWidget *control = nullptr;
        if (isMain) {
            control = mutedLabel(core::L(QStringLiteral("projectSettings.editorMain")), QStringLiteral("md"), m_editorFiles);
        } else {
            auto *use = new PillButton(core::L(QStringLiteral("projectSettings.editorUse")), PillButton::Variant::Secondary, m_editorFiles);
            use->setIconName(EditorLaunch::iconName(entry));
            const QString path = entry.path;
            connect(use, &QPushButton::clicked, this, [saveMain, path] { saveMain(path); });
            control = use;
        }
        m_editorFilesLayout->addWidget(makeSettingsRow(m_editorFiles, file, EditorLaunch::programName(entry), control));
        if (!isMain)
            control->setToolTip(core::L(QStringLiteral("projectSettings.editorUseHint")));
    }
    if (chosen) {
        auto *back = new PillButton(core::L(QStringLiteral("projectSettings.editorBackToFound")), PillButton::Variant::Ghost, m_editorFiles);
        connect(back, &QPushButton::clicked, this, [saveMain] { saveMain(std::nullopt); });
        m_editorFilesLayout->addWidget(makeSettingsRow(m_editorFiles, core::L(QStringLiteral("projectSettings.editorFound")),
                                                       core::L(QStringLiteral("projectSettings.editorBackToFoundHint")), back));
    }
    auto *pick = new PillButton(core::L(QStringLiteral("projectSettings.editorPickFile")), PillButton::Variant::Secondary, m_editorFiles);
    pick->setIconName(QStringLiteral("open-folder"));
    connect(pick, &QPushButton::clicked, this, [this, root, saveMain] {
        const QString picked = QFileDialog::getOpenFileName(this, core::L(QStringLiteral("projectSettings.editorPickTitle")), root);
        if (picked.isEmpty())
            return;
        const QString relative = QDir(root).relativeFilePath(picked);
        if (relative.startsWith(QLatin1String("..")) || QDir::isAbsolutePath(relative)) {
            QMessageBox::information(this, core::L(QStringLiteral("projectSettings.editorPickTitle")),
                                     core::L(QStringLiteral("projectSettings.editorOutside")));
            return;
        }
        saveMain(relative);
    });
    const bool nothing = rows.isEmpty();
    m_editorFilesLayout->addWidget(makeSettingsRow(
        m_editorFiles, core::L(nothing ? QStringLiteral("projectSettings.editorNothingTitle") : QStringLiteral("projectSettings.editorPickFileLabel")),
        core::L(nothing ? QStringLiteral("projectSettings.editorNothingBody") : QStringLiteral("projectSettings.editorPickFileHint")), pick));

    // The program for the main one, on this computer only.
    while (QLayoutItem *item = m_editorProgramLayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    m_editorProgram->setVisible(main.has_value());
    if (!main)
        return;
    const core::ProjectEditors::Entry entry = *main;
    const bool byHand = EditorLaunch::isChosenByHand(entry, localFolder);
    const QString program = EditorLaunch::programFor(entry, root, localFolder);
    const QString hint = byHand ? core::L(QStringLiteral("projectSettings.editorProgramChosen"), {{QStringLiteral("path"), QDir::toNativeSeparators(program)}})
                         : !program.isEmpty()
                             ? core::L(QStringLiteral("projectSettings.editorProgramFound"), {{QStringLiteral("path"), QDir::toNativeSeparators(program)}})
                         : core::ProjectEditors::needsProgram(entry) ? core::L(QStringLiteral("projectSettings.editorProgramMissing"))
                                                                     : core::L(QStringLiteral("projectSettings.editorProgramSystem"));
    auto *buttons = new QWidget(m_editorProgram);
    auto *line = new QHBoxLayout(buttons);
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(themeSpace(QStringLiteral("xs")));
    if (byHand) {
        auto *forget = new PillButton(core::L(QStringLiteral("projectSettings.editorForget")), PillButton::Variant::Ghost, buttons);
        connect(forget, &QPushButton::clicked, this, [this, entry, localFolder] {
            EditorLaunch::forgetProgram(entry, localFolder);
            reloadEditor();
        });
        line->addWidget(forget);
    }
    auto *change = new PillButton(core::L(QStringLiteral("projectSettings.editorChange")), PillButton::Variant::Secondary, buttons);
    change->setIconName(QStringLiteral("open-folder"));
    connect(change, &QPushButton::clicked, this, [this, entry, localFolder] {
        if (EditorLaunch::chooseProgram(this, entry, localFolder))
            reloadEditor();
    });
    line->addWidget(change);
    m_editorProgramLayout->addWidget(makeSettingsRow(m_editorProgram, EditorLaunch::programName(entry), hint, buttons));
}

void ProjectSettingsDialog::reloadServers()
{
    QPointer<ProjectSettingsDialog> self(this);
    m_backend.loadServers([self](const QList<core::ServerInfo> &servers) {
        if (self)
            self->showServers(servers);
    });
}

void ProjectSettingsDialog::showServers(const QList<core::ServerInfo> &servers)
{
    while (QLayoutItem *item = m_serversLayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    if (servers.isEmpty()) {
        m_serversLayout->addWidget(makeSettingsRow(m_servers, core::L(QStringLiteral("servers.none")), core::L(QStringLiteral("servers.noneHint")), new QWidget(m_servers)));
        return;
    }
    for (const core::ServerInfo &server : servers) {
        auto *buttons = new QWidget(m_servers);
        auto *line = new QHBoxLayout(buttons);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(themeSpace(QStringLiteral("xs")));
        const QString remote = server.remote;
        const QString label = server.label;
        if (!server.chosen && !server.copyOnly) {
            auto *use = new PillButton(core::L(QStringLiteral("servers.use")), PillButton::Variant::Secondary, buttons);
            use->setToolTip(core::L(QStringLiteral("servers.useHint"), {{QStringLiteral("server"), label}}));
            connect(use, &QPushButton::clicked, this, [this, remote] {
                whenSucceeded(this, m_backend.switchServer(remote), [this] { reloadServers(); });
            });
            line->addWidget(use);
        }
        if (!server.chosen) {
            auto *copyOnly = new PillButton(core::L(server.copyOnly ? QStringLiteral("servers.makeTeam") : QStringLiteral("servers.copyOnly")),
                                            PillButton::Variant::Ghost, buttons);
            copyOnly->setToolTip(core::L(server.copyOnly ? QStringLiteral("servers.makeTeamHint") : QStringLiteral("servers.copyOnlyHint")));
            connect(copyOnly, &QPushButton::clicked, this, [this, remote, makeCopy = !server.copyOnly] {
                whenSucceeded(this, m_backend.setServerCopyOnly(remote, makeCopy), [this] { reloadServers(); });
            });
            line->addWidget(copyOnly);
        }
        auto *rename = new PillButton(core::L(QStringLiteral("servers.rename")), PillButton::Variant::Ghost, buttons);
        rename->setToolTip(core::L(QStringLiteral("servers.renameHint")));
        connect(rename, &QPushButton::clicked, this, [this, remote, label] {
            bool ok = false;
            const QString name = QInputDialog::getText(this, core::L(QStringLiteral("servers.renameTitle")), core::L(QStringLiteral("servers.renamePrompt")),
                                                       QLineEdit::Normal, label, &ok);
            if (ok)
                whenSucceeded(this, m_backend.setServerLabel(remote, name), [this] { reloadServers(); });
        });
        line->addWidget(rename);
        if (!server.chosen && !server.first) {
            auto *remove = new PillButton(core::L(QStringLiteral("servers.remove")), PillButton::Variant::Ghost, buttons);
            remove->setIconName(QStringLiteral("close"));
            remove->setInkToken(QStringLiteral("color.action.discard"));
            remove->setToolTip(core::L(QStringLiteral("servers.removeHint")));
            connect(remove, &QPushButton::clicked, this, [this, remote, label] {
                if (QMessageBox::question(this, core::L(QStringLiteral("servers.removeQuestion"), {{QStringLiteral("server"), label}}),
                                          core::L(QStringLiteral("servers.removeBody"), {{QStringLiteral("server"), label}}),
                                          QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                    return;
                whenSucceeded(this, m_backend.removeServer(remote), [this] { reloadServers(); });
            });
            line->addWidget(remove);
        }
        const QString hint = server.chosen     ? core::L(QStringLiteral("servers.inUse"), {{QStringLiteral("address"), server.url}})
                             : server.copyOnly ? core::L(QStringLiteral("servers.copyOnlyNote"), {{QStringLiteral("address"), server.url}})
                                               : server.url;
        m_serversLayout->addWidget(makeSettingsRow(m_servers, label, hint, buttons));
    }
}

void ProjectSettingsDialog::addServer()
{
    AddServerDialog dialog(Profile::instance().connections(), QFileInfo(m_backend.state()->root()).fileName(), this);
    if (dialog.exec() != QDialog::Accepted || dialog.url().isEmpty())
        return;
    QPointer<ProjectSettingsDialog> self(this);
    auto added = std::make_shared<QString>();
    whenSucceeded(this, m_backend.addServer(dialog.url(), dialog.label(), [added](const QString &remote) { *added = remote; }), [self, added] {
        if (!self)
            return;
        self->reloadServers();
        if (added->isEmpty())
            return;
        // A new server is only useful once someone works there: offer to start now.
        const auto answer = QMessageBox::question(self, core::L(QStringLiteral("servers.useNowTitle")), core::L(QStringLiteral("servers.useNowBody")),
                                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (answer == QMessageBox::Yes)
            whenSucceeded(self, self->m_backend.switchServer(*added), [self] {
                if (self)
                    self->reloadServers();
            });
    });
}

void ProjectSettingsDialog::buildLookPage()
{
    using Look = core::ProjectConfig::ProjectLook;
    QVBoxLayout *page = addPage(core::L(QStringLiteral("projectSettings.lookTitle")), core::L(QStringLiteral("projectSettings.lookIntro")),
                                QStringLiteral("edit-file"));
    const QString root = m_backend.state() ? m_backend.state()->root() : QString();
    const QString folder = QFileInfo(root).fileName();
    QFile config(core::SharedRecords::settingsFile(root, QStringLiteral("config.json")));
    const Look chosen = core::ProjectConfig::look(config.open(QIODevice::ReadOnly) ? config.readAll() : QByteArray());
    auto look = std::make_shared<Look>(chosen);
    auto picture = std::make_shared<QByteArray>();
    auto pictureShown = std::make_shared<QPixmap>(projectPicture(root));
    const int padding = themeSpace(QStringLiteral("lg"));
    const int rowGap = themeSpace(QStringLiteral("md"));
    const int swatch = Theme::instance().size(QStringLiteral("icon.md"), 20) + 4;

    auto *card = new SettingsCard(this);
    auto *rows = new QVBoxLayout(card);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(0);
    const auto paddedRow = [card, padding, rowGap] {
        auto *row = new QWidget(card);
        auto *layout = new QVBoxLayout(row);
        layout->setContentsMargins(padding, rowGap, padding, rowGap);
        layout->setSpacing(themeSpace(QStringLiteral("sm")));
        return std::make_pair(row, layout);
    };
    const auto heading = [](const QString &text, QWidget *parent) {
        auto *label = new QLabel(text, parent);
        label->setFont(themeFont(QStringLiteral("md")));
        return label;
    };

    const int badgeSide = Theme::instance().size(QStringLiteral("avatar.lg"), 32) * 2;
    auto [nameRow, nameLayout] = paddedRow();
    auto *nameLine = new QHBoxLayout;
    nameLine->setSpacing(themeSpace(QStringLiteral("lg")));
    auto *preview = new QLabel(nameRow);
    preview->setFixedSize(badgeSide, badgeSide);
    auto *nameWords = new QVBoxLayout;
    nameWords->setSpacing(themeSpace(QStringLiteral("xs")));
    nameWords->addStretch(1);
    nameWords->addWidget(heading(core::L(QStringLiteral("projectSettings.lookName")), nameRow));
    auto *name = new QLineEdit(chosen.name, nameRow);
    name->setPlaceholderText(folder);
    name->setAccessibleName(core::L(QStringLiteral("projectSettings.lookName")));
    nameWords->addWidget(name);
    nameWords->addStretch(1);
    nameLine->addWidget(preview, 0, Qt::AlignVCenter);
    nameLine->addLayout(nameWords, 1);
    nameLayout->addLayout(nameLine);
    rows->addWidget(nameRow);

    const auto refresh = [this, preview, look, folder, badgeSide, pictureShown] {
        const Look shown = core::ProjectConfig::shownLook(*look, folder, Theme::instance().avatarColorCount());
        preview->setPixmap(projectBadgePixmap(shown, badgeSide, devicePixelRatioF(), *pictureShown));
    };
    connect(name, &QLineEdit::textChanged, this, [look, refresh](const QString &text) {
        look->name = text.trimmed();
        refresh();
    });

    auto *swatches = new QWidget(card);
    auto *colours = new QHBoxLayout(swatches);
    colours->setContentsMargins(0, 0, 0, 0);
    colours->setSpacing(themeSpace(QStringLiteral("xs")));
    auto *colourGroup = new QButtonGroup(swatches);
    for (int i = 0; i < Theme::instance().avatarColorCount(); ++i) {
        auto *button = new QToolButton(swatches);
        button->setCheckable(true);
        button->setFixedSize(swatch + 6, swatch + 6);
        button->setIcon(swatchIcon(Theme::instance().avatarColor(i), swatch + 4, devicePixelRatioF()));
        button->setIconSize(QSize(swatch + 4, swatch + 4));
        button->setAutoRaise(true);
        button->setStyleSheet(QStringLiteral("QToolButton { border: none; background: transparent; }"));
        button->setChecked(chosen.colorIndex == i);
        button->setAccessibleName(core::L(QStringLiteral("projectSettings.lookColour"), {{QStringLiteral("number"), i + 1}}));
        colourGroup->addButton(button, i);
        colours->addWidget(button);
    }
    connect(colourGroup, &QButtonGroup::idClicked, this, [look, refresh](int index) {
        look->colorIndex = index;
        refresh();
    });
    rows->addWidget(makeSettingsRow(card, core::L(QStringLiteral("projectSettings.lookColourLabel")),
                                    core::L(QStringLiteral("projectSettings.lookColourHint")), swatches));

    static const char *const icons[] = {"", "@letters", "folder", "file-3d", "file-image", "file-video", "file-audio", "unreal-level",
                                        "unreal-blueprint", "material", "file-code", "file-text", "versions", "snapshot",
                                        "sun", "server", "tag", "note", "big-file", "console", "help"};
    auto [iconRow, iconLayout] = paddedRow();
    iconLayout->addWidget(heading(core::L(QStringLiteral("projectSettings.lookIconLabel")), iconRow));
    auto *iconGrid = new QListWidget(iconRow);
    const int cell = swatch + 2 * themeSpace(QStringLiteral("md"));
    iconGrid->setViewMode(QListView::IconMode);
    iconGrid->setMovement(QListView::Static);
    iconGrid->setResizeMode(QListView::Adjust);
    iconGrid->setFrameShape(QFrame::NoFrame);
    iconGrid->viewport()->setAutoFillBackground(false);
    iconGrid->setIconSize(QSize(swatch, swatch));
    iconGrid->setGridSize(QSize(cell, cell));
    iconGrid->setUniformItemSizes(true);
    iconGrid->setItemDelegate(new ChoiceOutlineDelegate(iconGrid));
    iconGrid->setMouseTracking(true);
    iconGrid->setFixedHeight(2 * cell + 4);
    iconGrid->setAccessibleName(core::L(QStringLiteral("projectSettings.lookIcon")));
    for (const char *icon : icons) {
        const QString iconName = QString::fromLatin1(icon);
        auto *item = new QListWidgetItem(iconGrid);
        if (iconName.isEmpty() || iconName == core::ProjectConfig::kLettersIcon) {
            Look own = core::ProjectConfig::shownLook(*look, folder, Theme::instance().avatarColorCount());
            own.icon = iconName;
            item->setIcon(QIcon(projectBadgePixmap(own, swatch, devicePixelRatioF())));
            item->setToolTip(core::L(iconName.isEmpty() ? QStringLiteral("projectSettings.lookOwnCapybara")
                                                        : QStringLiteral("projectSettings.lookLetters")));
        } else {
            item->setIcon(themeIcon(iconName));
            item->setToolTip(iconName);
        }
        item->setData(Qt::UserRole, iconName);
        if (iconName == chosen.icon)
            iconGrid->setCurrentItem(item);
    }
    connect(iconGrid, &QListWidget::currentItemChanged, this, [look, refresh](QListWidgetItem *item) {
        if (!item)
            return;
        look->icon = item->data(Qt::UserRole).toString();
        refresh();
    });
    iconLayout->addWidget(iconGrid);
    auto *choosePicture = new PillButton(core::L(QStringLiteral("projectSettings.lookPicture")), PillButton::Variant::Secondary, iconRow);
    choosePicture->setIconName(QStringLiteral("file-image"));
    choosePicture->setToolTip(core::L(QStringLiteral("projectSettings.lookPictureHint")));
    connect(choosePicture, &QPushButton::clicked, this, [this, look, picture, pictureShown, iconGrid, refresh] {
        const QString file = QFileDialog::getOpenFileName(this, core::L(QStringLiteral("projectSettings.lookPicture")), QString(),
                                                          core::L(QStringLiteral("projectSettings.lookPictureFilter")));
        if (file.isEmpty())
            return;
        const QByteArray png = projectPictureFromFile(file);
        if (png.isEmpty())
            return;
        *picture = png;
        pictureShown->loadFromData(png, "PNG");
        look->icon = QString(core::ProjectConfig::kPictureIcon);
        const QSignalBlocker quiet(iconGrid);
        iconGrid->clearSelection();
        iconGrid->setCurrentItem(nullptr);
        refresh();
    });
    auto *makeCapybara = new PillButton(core::L(QStringLiteral("projectSettings.lookCapybara")), PillButton::Variant::Secondary, iconRow);
    makeCapybara->setIconName(QStringLiteral("edit-file"));
    makeCapybara->setToolTip(core::L(QStringLiteral("projectSettings.lookCapybaraHint")));
    connect(makeCapybara, &QPushButton::clicked, this, [this, look, folder, picture, pictureShown, iconGrid, refresh, made = std::make_shared<core::CapybaraLook>()] {
        const QString shownName = look->name.isEmpty() ? folder : look->name;
        CapybaraDialog maker(made->palette.isEmpty() ? capybaraFor(shownName) : *made, this);
        if (maker.exec() != QDialog::Accepted)
            return;
        *made = maker.look();
        *pictureShown = maker.picture(kCapybaraPictureSide);
        QBuffer buffer(picture.get());
        buffer.open(QIODevice::WriteOnly | QIODevice::Truncate);
        pictureShown->save(&buffer, "PNG");
        look->icon = QString(core::ProjectConfig::kPictureIcon);
        const QSignalBlocker quiet(iconGrid);
        iconGrid->clearSelection();
        iconGrid->setCurrentItem(nullptr);
        refresh();
    });
    auto *pictureButtons = new QHBoxLayout;
    pictureButtons->setSpacing(themeSpace(QStringLiteral("sm")));
    pictureButtons->addWidget(choosePicture);
    pictureButtons->addWidget(makeCapybara);
    pictureButtons->addStretch(1);
    iconLayout->addLayout(pictureButtons);
    rows->addWidget(iconRow);

    auto *saveRow = new QWidget(card);
    auto *saveLayout = new QHBoxLayout(saveRow);
    saveLayout->setContentsMargins(padding, rowGap, padding, rowGap);
    saveLayout->addWidget(mutedLabel(core::L(QStringLiteral("projectSettings.lookSaveHint")), QStringLiteral("sm"), saveRow), 1);
    auto *save = new PillButton(core::L(QStringLiteral("projectSettings.lookSave")), PillButton::Variant::Primary, saveRow);
    save->setIconName(QStringLiteral("save"));
    connect(save, &QPushButton::clicked, this, [this, look, picture] { whenSucceeded(this, m_backend.saveProjectLook(*look, *picture), [] {}); });
    saveLayout->addWidget(save);
    rows->addWidget(saveRow);
    page->addWidget(card);
    refresh();
}

QVBoxLayout *ProjectSettingsDialog::addPage(const QString &title, const QString &intro, const QString &iconName)
{
    auto *scroll = new QScrollArea(m_pages);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *page = new QWidget(scroll);
    auto *layout = new QVBoxLayout(page);
    const int gutter = themeSpace(QStringLiteral("lg"));
    layout->setContentsMargins(gutter, gutter, gutter, gutter);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    auto *heading = new QLabel(title, page);
    QFont headingFont = themeFont(QStringLiteral("hero"));
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);
    layout->addWidget(mutedLabel(intro, QStringLiteral("md"), page));
    layout->addSpacing(themeSpace(QStringLiteral("xs")));
    auto *content = new QVBoxLayout;
    content->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addLayout(content);
    layout->addStretch(1);
    scroll->setWidget(page);
    m_pages->addWidget(scroll);
    m_nav->addTab(title, intro, iconName);
    return content;
}

void ProjectSettingsDialog::reloadRules()
{
    const int request = ++m_reload;
    const QString root = m_backend.state()->root();
    QPointer<ProjectSettingsDialog> self(this);
    m_backend.loadLeftOut([self, request, root](const QList<core::LeftOutMatch> &matches) {
        if (self && request == self->m_reload)
            self->showRules(readTopList(root), matches);
    });
}

void ProjectSettingsDialog::showRules(const QByteArray &topList, const QList<core::LeftOutMatch> &matches)
{
    while (QLayoutItem *item = m_rulesLayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }

    QHash<QString, int> files;   // what each rule leaves out right now, files and whole folders apart
    QHash<QString, int> folders;
    QList<core::LeftOutMatch> otherLists; // rules in a folder's own list, one entry per rule
    QSet<QString> seenOther;
    for (const core::LeftOutMatch &match : matches) {
        const QString key = ruleKey(match.listPath, match.line);
        ++(match.path.endsWith(QLatin1Char('/')) ? folders : files)[key];
        if (match.listPath != QLatin1String(".gitignore") && core::IgnoreList::isProjectList(match.listPath) && !seenOther.contains(key)) {
            seenOther.insert(key);
            otherLists.append(match);
        }
    }

    const auto addRule = [this, &files, &folders](const QString &listPath, int line, const QString &pattern, bool byGitEase, bool exception) {
        auto *remove = new PillButton(core::L(QStringLiteral("projectSettings.removeRule")), PillButton::Variant::Ghost, m_rules);
        remove->setIconName(QStringLiteral("close"));
        remove->setInkToken(QStringLiteral("color.action.discard"));
        connect(remove, &QPushButton::clicked, this, [this, listPath, line, pattern] {
            runListChange(m_backend.removeLeaveOutRule(listPath, line, pattern));
        });
        QStringList about;
        const int fileCount = files.value(ruleKey(listPath, line));
        const int folderCount = folders.value(ruleKey(listPath, line));
        QStringList what;
        if (fileCount > 0)
            what << core::Ln(QStringLiteral("projectSettings.ruleFiles"), fileCount, {{QStringLiteral("count"), fileCount}});
        if (folderCount > 0)
            what << core::Ln(QStringLiteral("projectSettings.ruleFolders"), folderCount, {{QStringLiteral("count"), folderCount}});
        if (exception)
            about << core::L(QStringLiteral("projectSettings.ruleException"));
        else if (what.isEmpty())
            about << core::L(QStringLiteral("projectSettings.ruleNone"));
        else
            about << core::L(QStringLiteral("projectSettings.ruleCount"),
                             {{QStringLiteral("what"), what.size() == 1 ? what.constFirst()
                                                                       : core::L(QStringLiteral("projectSettings.ruleBoth"),
                                                                                 {{QStringLiteral("files"), what.at(0)}, {QStringLiteral("folders"), what.at(1)}})}});
        about << core::L(byGitEase ? QStringLiteral("projectSettings.ruleByGitEase") : QStringLiteral("projectSettings.ruleByHand"));
        if (listPath != QLatin1String(".gitignore"))
            about << core::L(QStringLiteral("projectSettings.ruleInList"), {{QStringLiteral("list"), listPath}});
        QWidget *row = makeSettingsRow(m_rules, pattern, about.join(QStringLiteral(" · ")), remove);
        remove->setAccessibleName(core::L(QStringLiteral("projectSettings.removeRuleNamed"), {{QStringLiteral("rule"), pattern}}));
        remove->setToolTip(core::L(QStringLiteral("projectSettings.removeRuleHint")));
        if (auto *name = row->findChild<QLabel *>())
            name->setFont(themeMonoFont(QStringLiteral("md")));
        m_rulesLayout->addWidget(row);
    };

    const QList<core::IgnoreRule> rules = core::IgnoreList::rulesOf(topList);
    for (const core::IgnoreRule &rule : rules)
        addRule(QStringLiteral(".gitignore"), rule.line, rule.pattern, rule.byGitEase, rule.exception);
    for (const core::LeftOutMatch &match : std::as_const(otherLists))
        addRule(match.listPath, match.line, match.pattern, false, match.pattern.startsWith(QLatin1Char('!')));

    if (rules.isEmpty() && otherLists.isEmpty()) {
        auto *nothing = new QWidget(m_rules);
        auto *nothingLayout = new QVBoxLayout(nothing);
        const int padding = themeSpace(QStringLiteral("lg"));
        nothingLayout->setContentsMargins(padding, padding, padding, padding);
        nothingLayout->addWidget(mutedLabel(core::L(QStringLiteral("projectSettings.noRules")), QStringLiteral("md"), nothing));
        m_rulesLayout->addWidget(nothing);
    }
    m_rules->update();
}

void ProjectSettingsDialog::runListChange(core::GitOperation *operation)
{
    setEnabled(false);
    onFinished(this, operation, [this] {
        setEnabled(true);
        reloadRules();
    }, [this](const core::UserFacingError &error) {
        setEnabled(true);
        if (error.isError())
            ErrorDialog::showError(error, this);
        reloadRules();
    });
}

void ProjectSettingsDialog::reloadSpace()
{
    const int request = ++m_spaceReload;
    QPointer<ProjectSettingsDialog> self(this);
    m_backend.loadBigFileSpace(m_actions.bigFileKeepDays, [self, request](const core::BigFileSpace &space) {
        if (!self || request != self->m_spaceReload)
            return;
        self->m_lastSpace = space;
        const QLocale locale;
        const auto size = [&locale](qint64 bytes) { return locale.formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat); };
        QString text = core::L(QStringLiteral("projectSettings.spaceUsed"), {{QStringLiteral("size"), size(space.totalBytes)}});
        if (!space.available)
            text += QLatin1Char('\n') + core::L(QStringLiteral("projectSettings.spaceNotOnline"));
        else if (space.clearableBytes > 0)
            text += QLatin1Char('\n') + core::L(QStringLiteral("projectSettings.spaceCanGo"), {{QStringLiteral("size"), size(space.clearableBytes)}});
        else
            text += QLatin1Char('\n') + core::L(QStringLiteral("projectSettings.spaceNothingToGo"));
        if (space.keptForWork > 0)
            text += QLatin1Char('\n') + core::Ln(QStringLiteral("projectSettings.spaceKeptForWork"), space.keptForWork);
        self->m_space->setText(text);
        self->m_freeSpace->setEnabled(space.available && space.clearableBytes > 0);
    });
}

void ProjectSettingsDialog::freeUpSpace()
{
    const QString size = QLocale().formattedDataSize(m_lastSpace.clearableBytes, 1, QLocale::DataSizeTraditionalFormat);
    QMessageBox ask(QMessageBox::Question, core::L(QStringLiteral("projectSettings.freeUpTitle"), {{QStringLiteral("size"), size}}),
                    core::Ln(QStringLiteral("projectSettings.freeUpBody"), m_actions.bigFileKeepDays), QMessageBox::NoButton, this);
    QPushButton *free = ask.addButton(core::L(QStringLiteral("projectSettings.freeUpConfirm")), QMessageBox::AcceptRole);
    ask.addButton(core::L(QStringLiteral("projectSettings.freeUpKeep")), QMessageBox::RejectRole);
    ask.setDefaultButton(free);
    ask.exec();
    if (ask.clickedButton() != free)
        return;
    m_freeSpace->setEnabled(false);
    m_space->setText(core::L(QStringLiteral("projectSettings.spaceClearing")));
    core::GitOperation *clearing = m_backend.clearOldBigFiles(m_actions.bigFileKeepDays, false);
    connect(clearing, &core::GitOperation::finished, this, &ProjectSettingsDialog::reloadSpace); // done or not, show what is there
    whenSucceeded(this, clearing, [] {});
}

void ProjectSettingsDialog::reloadKinds()
{
    const int request = ++m_kindsReload;
    QPointer<ProjectSettingsDialog> self(this);
    m_backend.loadLargeFileSetup([self, request](const core::LargeFileSetup &setup) {
        if (self && request == self->m_kindsReload)
            self->showKinds(setup.trackedPatterns);
    });
}

void ProjectSettingsDialog::showKinds(const QStringList &tracked)
{
    while (QLayoutItem *item = m_kindsLayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const QString usual = core::LargeFileTypes::summarize(tracked);
    m_presetKinds->setVisible(!usual.isEmpty());
    m_presetKinds->setText(core::L(QStringLiteral("projectSettings.kindsUsual"), {{QStringLiteral("kinds"), usual}}));

    const QStringList own = core::LargeFileTypes::ownPatterns(tracked);
    for (const QString &pattern : own) {
        auto *remove = new PillButton(core::L(QStringLiteral("projectSettings.removeKind")), PillButton::Variant::Ghost, m_kinds);
        remove->setIconName(QStringLiteral("close"));
        remove->setInkToken(QStringLiteral("color.action.discard"));
        remove->setAccessibleName(core::L(QStringLiteral("projectSettings.removeKindNamed"), {{QStringLiteral("kind"), pattern}}));
        remove->setToolTip(core::L(QStringLiteral("projectSettings.removeKindHint")));
        connect(remove, &QPushButton::clicked, this, [this, pattern] { runKindChange(m_backend.setLargeFileTypes({}, QStringList{pattern})); });
        QWidget *row = makeSettingsRow(m_kinds, pattern, core::L(QStringLiteral("projectSettings.kindAbout")), remove);
        if (auto *name = row->findChild<QLabel *>())
            name->setFont(themeMonoFont(QStringLiteral("md")));
        m_kindsLayout->addWidget(row);
    }
    if (own.isEmpty()) {
        auto *nothing = new QWidget(m_kinds);
        auto *nothingLayout = new QVBoxLayout(nothing);
        const int padding = themeSpace(QStringLiteral("lg"));
        nothingLayout->setContentsMargins(padding, padding, padding, padding);
        nothingLayout->addWidget(mutedLabel(core::L(QStringLiteral("projectSettings.noKinds")), QStringLiteral("md"), nothing));
        m_kindsLayout->addWidget(nothing);
    }
    m_kinds->update();
}

void ProjectSettingsDialog::runKindChange(core::GitOperation *operation)
{
    setEnabled(false);
    onFinished(this, operation, [this] {
        setEnabled(true);
        reloadKinds();
    }, [this](const core::UserFacingError &error) {
        setEnabled(true);
        if (error.isError())
            ErrorDialog::showError(error, this);
        reloadKinds();
    });
}

QWidget *ProjectSettingsDialog::makeAsTextCard(const QString &fileName, const QString &hint, const std::function<void()> &edit)
{
    auto *card = new SettingsCard(this);
    auto *rows = new QVBoxLayout(card);
    rows->setContentsMargins(0, 0, 0, 0);
    auto *asText = new PillButton(core::L(QStringLiteral("projectSettings.editAsText")), PillButton::Variant::Secondary, card);
    asText->setIconName(QStringLiteral("edit-file"));
    connect(asText, &QPushButton::clicked, this, edit);
    rows->addWidget(makeSettingsRow(card, core::L(QStringLiteral("projectSettings.editAsTextLabel"), {{QStringLiteral("file"), fileName}}),
                                    hint, asText));
    return card;
}

std::optional<QByteArray> ProjectSettingsDialog::askFileText(const QString &fileName, const QString &intro, const QByteArray &contents)
{
    QDialog dialog(this);
    dialog.setWindowTitle(core::L(QStringLiteral("projectSettings.textTitle"), {{QStringLiteral("file"), fileName}}));
    auto *about = mutedLabel(intro, QStringLiteral("md"), &dialog);
    about->setWordWrap(true);
    auto *text = new QPlainTextEdit(&dialog);
    text->setFont(themeMonoFont(QStringLiteral("md")));
    text->setPlainText(QString::fromUtf8(contents));
    auto *buttons = new QDialogButtonBox(&dialog);
    QPushButton *save = buttons->addButton(core::L(QStringLiteral("projectSettings.textSave")), QDialogButtonBox::AcceptRole);
    buttons->addButton(core::L(QStringLiteral("projectSettings.textCancel")), QDialogButtonBox::RejectRole);
    save->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto *layout = new QVBoxLayout(&dialog);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addWidget(about);
    layout->addWidget(text, 1);
    layout->addWidget(buttons);
    dialog.resize(560, 440);
    if (dialog.exec() != QDialog::Accepted)
        return std::nullopt;
    QString written = text->toPlainText();
    if (!written.isEmpty() && !written.endsWith(QLatin1Char('\n')))
        written += QLatin1Char('\n');
    return written.toUtf8();
}

void ProjectSettingsDialog::editAsText()
{
    const std::optional<QByteArray> contents = askFileText(QStringLiteral(".gitignore"), core::L(QStringLiteral("projectSettings.textIntro")),
                                                           readTopList(m_backend.state()->root()));
    if (contents)
        runListChange(m_backend.saveLeaveOutList(*contents));
}

void ProjectSettingsDialog::editKindsAsText()
{
    QFile file(core::PathUtils::absolutePath(m_backend.state()->root(), QStringLiteral(".gitattributes")));
    const QByteArray before = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    const std::optional<QByteArray> contents = askFileText(QStringLiteral(".gitattributes"),
                                                           core::L(QStringLiteral("projectSettings.kindsTextIntro")), before);
    if (contents)
        runKindChange(m_backend.saveLargeFileList(*contents));
}

} // namespace gitease::ui
