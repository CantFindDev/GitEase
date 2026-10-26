#include "ui/tutorial/TourAnchor.h"
#include "ui/widgets/NoticeBar.h"
#include "ui/shell/Shortcuts.h"
#include "ui/views/ChangesView.h"
#include "core/model/FileLock.h"
#include "core/i18n/Localization.h"
#include "ui/dialogs/BringBackDialog.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include "core/fs/PathUtils.h"
#include "core/lfs/BigFiles.h"
#include "core/safety/SecretScan.h"
#include "core/local/Drafts.h"
#include "core/lfs/IgnoreList.h"
#include "core/lfs/LargeFileTypes.h"
#include "core/model/FileTreeModel.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "ui/OperationFeedback.h"
#include "ui/dialogs/BigFileOfferDialog.h"
#include "ui/dialogs/SecretWarningDialog.h"
#include "ui/dialogs/ErrorDialog.h"
#include "ui/dialogs/IdentityDialog.h"
#include "ui/dialogs/MergeEditorDialog.h"
#include "ui/dialogs/TextEditorDialog.h"
#include "ui/dialogs/VersionNameDialog.h"
#include "app/settings/AppSettings.h"
#include "ui/components/KeepSelection.h"
#include "ui/components/FileMenu.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/components/Labels.h"
#include "ui/components/RegionSplit.h"
#include "ui/components/FileListControls.h"
#include "ui/components/Skeleton.h"
#include "ui/widgets/DiffView.h"
#include "ui/shell/Profile.h"
#include "ui/shell/StudioSelection.h"
#include "ui/widgets/FileTableHeader.h"
#include "ui/widgets/FileTreeDelegate.h"
#include "ui/widgets/SnapshotComposer.h"

#include <QActionGroup>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QSplitter>
#include <QTreeView>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

namespace gitease::ui {
namespace {

/// The paths of `files`.
QStringList filePaths(const QList<core::FileChange> &files)
{
    QStringList paths;
    for (const core::FileChange &file : files)
        paths.append(file.path);
    return paths;
}

/// The paths `files` name, both sides of a rename included.
QStringList discardedPaths(const QList<core::FileChange> &files)
{
    QStringList paths;
    for (const core::FileChange &file : files) {
        paths.append(file.path);
        if (!file.originalPath.isEmpty())
            paths.append(file.originalPath);
    }
    return paths;
}

/// Above this many changed files the Size column is left out: reading every file's size on each
/// refresh would cost more than the column is worth.
constexpr qsizetype kMaxSizedFiles = 2000;

/// How long typing must pause before the draft is written to disk.
constexpr int kDraftPauseMs = 500;

// Translucent amber reads well on both light and dark backgrounds.
QString warningStyle()
{
    return Theme::instance().tintedBoxCss(QStringLiteral("color.notice.warning"),
                                          QStringLiteral("alpha.noticeFill"),
                                          QStringLiteral("alpha.noticeBorder"));
}

QModelIndex firstFile(const core::FileTreeModel &model, const QModelIndex &parent = {})
{
    for (int row = 0; row < model.rowCount(parent); ++row) {
        const QModelIndex index = model.index(row, 0, parent);
        if (!index.data(core::FileTreeModel::IsFolderRole).toBool())
            return index;
        if (const QModelIndex inside = firstFile(model, index); inside.isValid())
            return inside;
    }
    return {};
}

} // namespace

ChangesView::ChangesView(core::IGitBackend &backend, const platform::IPlatform &platform,
                         app::AppSettings &settings, UndoPresenter undo, QWidget *parent)
    : QWidget(parent)
    , m_backend(backend)
    , m_platform(platform)
    , m_state(*backend.state())
    , m_model(*backend.state()->changedFiles())
    , m_collisionWarning(new QLabel(this))
    , m_renameBanner(new QWidget(this))
    , m_renameText(new QLabel(m_renameBanner))
    , m_selectAll(new QCheckBox(core::L(QStringLiteral("changes.changedFiles")), this))
    , m_search(new SearchField(core::L(QStringLiteral("changes.searchPlaceholder")), this))

    , m_summary(new QLabel(this))
    , m_bulkBar(new QWidget(this))
    , m_bulkText(new QLabel(m_bulkBar))
    , m_discardSelected(new PillButton(core::L(QStringLiteral("changes.discardDots")), PillButton::Variant::Danger, this))
    , m_discardDeciding(new PillButton(core::L(QStringLiteral("changes.discardDots")), PillButton::Variant::Danger, this))
    , m_files(new QTreeView(this))
    , m_emptyState(new EmptyState(MascotFace::Calm, core::L(QStringLiteral("changes.emptyTitle")),
                                  core::L(QStringLiteral("changes.emptyBody")), this))
    , m_composer(new SnapshotComposer(this))
    , m_draftTimer(new QTimer(this))
    , m_decisionButtons(new QWidget(this))
    , m_decisionText(new QLabel(m_decisionButtons))
    , m_keepMine(new QPushButton(m_decisionButtons))
    , m_keepTheirs(new QPushButton(m_decisionButtons))
    , m_keepBoth(new QPushButton(core::L(QStringLiteral("changes.keepAllLinesBoth")), m_decisionButtons))
    , m_combine(new QPushButton(core::L(QStringLiteral("changes.combineLineByLineMore")), m_decisionButtons))
    , m_keepBothFiles(new QPushButton(core::L(QStringLiteral("changes.keepBothSeparateFiles")), m_decisionButtons))
    , m_reserveBar(new QWidget(this))
    , m_reserveText(new QLabel(m_reserveBar))
    , m_reserveButton(new QPushButton(m_reserveBar))
    , m_preview(new DiffView(&settings, this))
    , m_undo(std::move(undo))
    , m_settings(settings)
{
    m_preview->setNotesSource(&m_state);
    m_preview->setNotesScope([this](const QString &path) { return m_state.pendingNotesAbout(path); });
    m_preview->setHoldsNotes(true);
    connect(&m_state, &core::RepositoryState::fileNotesChanged, this, [this] { m_model.setNoteCounts(m_state.pendingNoteCounts()); });
    m_model.setOtherVersionChanges(m_state.otherVersionChanges());
    connect(&m_state, &core::RepositoryState::otherVersionChangesChanged, this,
            [this] { m_model.setOtherVersionChanges(m_state.otherVersionChanges()); });
    // ---- Warnings ----
    m_collisionWarning->setStyleSheet(QStringLiteral("QLabel { %1 padding: 8px; }").arg(warningStyle()));
    m_collisionWarning->setWordWrap(true);
    m_collisionWarning->hide();

    m_renameBanner->setObjectName(QStringLiteral("renameBanner"));
    m_renameBanner->setAttribute(Qt::WA_StyledBackground);
    m_renameBanner->setStyleSheet(QStringLiteral("#renameBanner { %1 }").arg(warningStyle()));
    m_renameText->setWordWrap(true);
    auto *includeRenames = new QPushButton(core::L(QStringLiteral("changes.includeNewNames")), m_renameBanner);
    connect(includeRenames, &QPushButton::clicked, this, &ChangesView::includeCaseRenames);
    auto *bannerLayout = new QHBoxLayout(m_renameBanner);
    const int bannerPad = themeSpace(QStringLiteral("sm"));
    bannerLayout->setContentsMargins(bannerPad, bannerPad, bannerPad, bannerPad);
    bannerLayout->addWidget(m_renameText, 1);
    bannerLayout->addWidget(includeRenames, 0, Qt::AlignVCenter);
    m_renameBanner->hide();

    // ---- Left: changed files + composer ----
    m_selectAll->setToolTip(Shortcuts::tip(core::L(QStringLiteral("changes.tickUntickAllFiles")), QStringLiteral("tickAll")));
    QFont selectAllFont = m_selectAll->font();
    selectAllFont.setBold(true);
    m_selectAll->setFont(selectAllFont);
    connect(m_selectAll, &QCheckBox::clicked, this, [this] {
        m_model.setAllChecked(m_model.checkedCount() < m_model.tickableCount());
    });

    // ---- Finding one file among many, and how the list is arranged ----
    m_search->setToolTip(Shortcuts::tip(core::L(QStringLiteral("changes.searchHint")), QStringLiteral("search")));
    m_discardSelected->setToolTip(Shortcuts::tip(core::L(QStringLiteral("changes.discardSelectedHint")), QStringLiteral("discard")));
    connect(m_search, &SearchField::searchChanged, this, [this](const QString &text) {
        m_model.setFilter(text);
        updateCounts();
    });

    m_summary->setFont(themeFont(QStringLiteral("sm")));
    m_summary->setForegroundRole(QPalette::PlaceholderText);

    // The eye, like a file manager's "show hidden files": lists what the project leaves out too.
    m_showLeftOut = new IconButton(QStringLiteral("eye-off"), core::L(QStringLiteral("changes.showLeftOutHint")), this, false);
    m_showLeftOut->setCheckable(true);
    m_showLeftOut->setAccessibleName(core::L(QStringLiteral("changes.showLeftOut")));
    connect(m_showLeftOut, &QToolButton::toggled, this, [this](bool shown) {
        m_settings.setShowLeftOut(shown);
        setLeftOutShown(shown);
    });
    m_leftOutBar = new NoticeBar(NoticeBar::Tone::Neutral, this);
    m_leftOutBar->setIconName(QStringLiteral("eye-off"));
    m_leftOutBar->hide();

    // Several files selected: what can be done to all of them, as buttons rather than only a
    // right-click menu (docs/ui/05 §1c).
    m_bulkText->setFont(themeFont(QStringLiteral("sm")));
    auto *bulkTick = new PillButton(core::L(QStringLiteral("changes.bulkTick")), PillButton::Variant::Ghost, m_bulkBar);
    bulkTick->setIconName(QStringLiteral("check"));
    auto *bulkUntick = new PillButton(core::L(QStringLiteral("changes.bulkUntick")), PillButton::Variant::Ghost, m_bulkBar);
    bulkUntick->setIconName(QStringLiteral("close"));
    auto *bulkDiscard = new PillButton(core::L(QStringLiteral("changes.bulkDiscard")), PillButton::Variant::Danger, m_bulkBar);
    bulkDiscard->setIconName(QStringLiteral("discard"));
    connect(bulkTick, &QPushButton::clicked, this, [this] { setChecked(selectedFiles(), true); });
    connect(bulkUntick, &QPushButton::clicked, this, [this] { setChecked(selectedFiles(), false); });
    connect(bulkDiscard, &QPushButton::clicked, this, [this] { confirmAndDiscard(selectedFiles()); });
    for (PillButton *discard : {m_discardSelected, m_discardDeciding}) {
        discard->setIconName(QStringLiteral("discard"));
        discard->setInkToken(QStringLiteral("color.action.discard"));
        discard->setToolTip(m_discardSelected->toolTip());
        connect(discard, &QPushButton::clicked, this, [this] { confirmAndDiscard(selectedFiles()); });
    }
    auto *bulkLayout = new QHBoxLayout(m_bulkBar);
    bulkLayout->setContentsMargins(themeSpace(QStringLiteral("sm")), 0, 0, 0);
    bulkLayout->setSpacing(themeSpace(QStringLiteral("xs")));
    bulkLayout->addWidget(m_bulkText);
    bulkLayout->addStretch(1);
    bulkLayout->addWidget(bulkTick);
    bulkLayout->addWidget(bulkUntick);
    bulkLayout->addWidget(bulkDiscard);
    m_bulkBar->hide();

    m_files->setModel(&m_model);
    Shortcuts::add(m_files, QStringLiteral("tick"), Qt::WidgetShortcut, [this] {
        const QList<core::FileChange> files = selectedFiles();
        if (files.isEmpty())
            return;
        const bool ticked = m_files->currentIndex().data(Qt::CheckStateRole).toInt() == Qt::Checked;
        setChecked(files, !ticked);
    });
    Shortcuts::add(this, QStringLiteral("tickAll"), Qt::WidgetWithChildrenShortcut, [this] {
        m_model.setAllChecked(m_model.checkedCount() < m_model.tickableCount());
    });
    Shortcuts::add(this, QStringLiteral("writeTitle"), Qt::WidgetWithChildrenShortcut, [this] {
        if (m_composer->isVisible())
            m_composer->focusTitle();
    });
    Shortcuts::add(this, QStringLiteral("discard"), Qt::WidgetWithChildrenShortcut, [this] {
        if ((m_discardSelected->isVisible() || m_discardDeciding->isVisible()) && m_discardSelected->isEnabled())
            confirmAndDiscard(selectedFiles());
    });
    Shortcuts::add(this, QStringLiteral("putAside"), Qt::WidgetWithChildrenShortcut, [this] {
        if (!m_model.files().isEmpty() && !m_state.status().needsDecisions())
            putAside();
    });
    Shortcuts::add(this, QStringLiteral("openFile"), Qt::WidgetWithChildrenShortcut, [this] {
        const QString absolute = core::PathUtils::absolutePath(m_state.root(), m_currentPath);
        if (!m_currentPath.isEmpty() && QFileInfo::exists(absolute))
            openOnDisk(this, &m_state, absolute);
    });
    auto *fileDelegate = new FileTreeDelegate(m_files);
    m_files->setItemDelegate(fileDelegate);
    connect(&m_state, &core::RepositoryState::opened, fileDelegate,
            [this, fileDelegate] { fileDelegate->setRepositoryRoot(m_state.root()); });
    connect(fileDelegate, &FileTreeDelegate::decideRequested, this, &ChangesView::showDecisionFor);
    connect(fileDelegate, &FileTreeDelegate::reserveRequested, this, [this](const QString &path) { reserveOrGiveBack(path, true); });
    m_files->setHeaderHidden(true);
    m_files->setUniformRowHeights(true);
    m_files->setFrameShape(QFrame::NoFrame);
    m_files->setAutoFillBackground(false);
    m_files->viewport()->setAutoFillBackground(false);
    m_files->setMouseTracking(true);
    m_files->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_files->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_files, &QTreeView::customContextMenuRequested, this, &ChangesView::showContextMenu);
    connect(m_files->selectionModel(), &QItemSelectionModel::currentChanged, this, &ChangesView::onCurrentChanged);
    connect(m_files->selectionModel(), &QItemSelectionModel::selectionChanged, this, &ChangesView::updateSelectionActions);
    connect(m_files, &QTreeView::collapsed, this, [this](const QModelIndex &index) {
        m_collapsedFolders.insert(index.data(core::FileTreeModel::PathRole).toString());
    });
    connect(m_files, &QTreeView::expanded, this, [this](const QModelIndex &index) {
        m_collapsedFolders.remove(index.data(core::FileTreeModel::PathRole).toString());
    });

    connect(m_emptyState->setButton(core::L(QStringLiteral("project.openProjectFolder")), QStringLiteral("open-folder")),
            &QPushButton::clicked, this, [this] { m_platform.revealInFileManager(m_state.root()); });

    connect(m_composer, &SnapshotComposer::saveRequested, this, &ChangesView::save);
    m_composer->setSaveAndSync(settings.saveAndSync());
    m_composer->setChosenDescriptionHeight(settings.composerDescriptionHeight());
    connect(m_composer, &SnapshotComposer::chosenDescriptionHeightChanged, this,
            [&settings](int height) { settings.setComposerDescriptionHeight(height); });
    m_composer->setAdvanced(settings.advancedMode());
    m_preview->setEditHandler([this](const QString &absolutePath) {
        openInEditor(QDir(m_state.root()).relativeFilePath(absolutePath));
    });
    connect(m_composer, &SnapshotComposer::saveAndSyncChanged, this, [&settings](bool on) { settings.setSaveAndSync(on); });
    connect(m_composer, &SnapshotComposer::putAsideRequested, this, &ChangesView::putAside);
    m_draftTimer->setSingleShot(true);
    m_draftTimer->setInterval(kDraftPauseMs);
    connect(m_draftTimer, &QTimer::timeout, this, &ChangesView::saveDraft);
    connect(m_composer, &SnapshotComposer::draftChanged, m_draftTimer, qOverload<>(&QTimer::start));

    // ---- Decisions for a file both sides changed ----
    m_decisionText->setWordWrap(true);
    m_keepBoth->setToolTip(core::L(QStringLiteral("changes.textFilesOnlyEveryChangedLine")));
    m_combine->setToolTip(core::L(QStringLiteral("changes.textFilesPickExactlyLinesKeep")));
    m_keepBothFiles->setToolTip(core::L(QStringLiteral("changes.nothingLostVersionKeepsNameOther")));
    QFont combineFont = m_combine->font();
    combineFont.setBold(true);
    m_combine->setFont(combineFont);
    connect(m_combine, &QPushButton::clicked, this, &ChangesView::openMergeEditor);
    connect(m_keepBothFiles, &QPushButton::clicked, this, [this] { decide(core::ConflictChoice::BothFiles); });
    auto *openInEditor = new QPushButton(core::L(QStringLiteral("changes.openEditor")), m_decisionButtons);
    auto *editedByHand = new QPushButton(core::L(QStringLiteral("changes.iFixedByHand")), m_decisionButtons);
    m_decisionChoices = {m_keepMine, m_keepTheirs, m_combine, nullptr, m_keepBothFiles, m_keepBoth, openInEditor, editedByHand};
    editedByHand->setToolTip(core::L(QStringLiteral("changes.useAfterEditingFileYourselfContains")));
    connect(m_keepMine, &QPushButton::clicked, this, [this] { decide(core::ConflictChoice::Mine); });
    connect(m_keepTheirs, &QPushButton::clicked, this, [this] { decide(core::ConflictChoice::Theirs); });
    connect(m_keepBoth, &QPushButton::clicked, this, [this] { decide(core::ConflictChoice::Both); });
    connect(editedByHand, &QPushButton::clicked, this, [this] { decide(core::ConflictChoice::EditedByHand); });
    connect(openInEditor, &QPushButton::clicked, this, [this] {
        openOnDisk(this, &m_state, core::PathUtils::absolutePath(m_state.root(), m_currentPath));
    });
    auto *decisionLayout = new QVBoxLayout(m_decisionButtons);
    decisionLayout->setContentsMargins(0, 0, 0, themeSpace(QStringLiteral("sm")));
    auto *decisionRow = new QHBoxLayout;
    for (QPushButton *button : {m_keepMine, m_keepTheirs, m_combine})
        decisionRow->addWidget(button);
    decisionRow->addStretch();
    auto *moreRow = new QHBoxLayout;
    auto *more = new QLabel(core::L(QStringLiteral("changes.moreWays")), m_decisionButtons);
    more->setForegroundRole(QPalette::PlaceholderText);
    moreRow->addWidget(more);
    for (QPushButton *button : {m_keepBothFiles, m_keepBoth, openInEditor, editedByHand})
        moreRow->addWidget(button);
    moreRow->addStretch();
    decisionLayout->addWidget(m_decisionText);
    decisionLayout->addLayout(decisionRow);
    decisionLayout->addLayout(moreRow);
    m_decisionButtons->hide();

    auto *left = new QWidget(this);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    m_composer->addAction(m_discardSelected);
    markTourAnchor(this, QStringLiteral("changes.view"));
    markTourAnchor(m_composer, QStringLiteral("changes.composer"));
    markTourAnchor(m_discardSelected, QStringLiteral("changes.discard"));
    markTourAnchor(m_files, QStringLiteral("changes.files"));
    markTourAnchor(m_keepMine, QStringLiteral("decision.keepMine"));
    m_composer->setTagSource([this] { return m_state.tagDefinitions(); },
                             [this](const QList<core::TagDefinition> &tags) { whenSucceeded(this, m_backend.saveTagLists(std::nullopt, tags), [] {}); });
    auto *searchRow = new QHBoxLayout;
    searchRow->setSpacing(themeSpace(QStringLiteral("sm")));
    m_search->setMaximumWidth(Theme::instance().size(QStringLiteral("searchMax"), 420));
    searchRow->addWidget(m_search, 100);
    searchRow->addStretch(1);
    searchRow->addWidget(m_showLeftOut);
    m_searchRow = searchRow;
    auto *countRow = new QHBoxLayout;
    countRow->setSpacing(themeSpace(QStringLiteral("sm")));
    countRow->addWidget(m_selectAll);
    countRow->addWidget(m_summary);
    countRow->addStretch(1);
    countRow->addWidget(m_discardDeciding);
    m_saveNotice = new NoticeBar(NoticeBar::Tone::Warning, this);
    m_saveNotice->setIconName(QStringLiteral("lock"));
    m_saveNotice->hide();
    m_heldNotice = new NoticeBar(NoticeBar::Tone::Warning, this);
    m_heldNotice->setIconName(QStringLiteral("lock"));
    m_heldNotice->hide();
    m_otherVersionNotice = new NoticeBar(NoticeBar::Tone::Warning, this);
    m_otherVersionNotice->setIconName(QStringLiteral("version"));
    m_otherVersionNotice->hide();
    leftLayout->addWidget(m_composer);
    leftLayout->addWidget(m_heldNotice);
    leftLayout->addWidget(m_otherVersionNotice);
    leftLayout->addWidget(m_saveNotice);
    leftLayout->addLayout(searchRow);
    leftLayout->addLayout(countRow);
    leftLayout->addWidget(m_bulkBar);
    leftLayout->addWidget(m_leftOutBar);
    m_columns = new FileTableHeader(m_files, m_model, left);
    m_table = FileTableHeader::framed(m_columns, m_files, left);
    leftLayout->addWidget(m_table, 1);
    m_arrange = new FileListControls(m_files, m_table, m_model, m_settings, this);
    m_arrange->addTo(m_searchRow);
    leftLayout->addWidget(m_arrange->grid(), 1);
    m_arrange->setRepositoryRoot(m_state.root());
    connect(&m_state, &core::RepositoryState::opened, m_arrange, [this] { m_arrange->setRepositoryRoot(m_state.root()); });
    connect(m_arrange, &FileListControls::contextMenuRequested, this, &ChangesView::showContextMenuIn);
    connect(m_arrange, &FileListControls::arrangementChanged, this, [this] {
        onListRebuilt();
        updateCounts();
    });
    leftLayout->addWidget(m_emptyState, 1);
    m_skeleton = new Skeleton(Skeleton::Shape::FileRows, this, m_files);
    m_skeleton->alsoOver(m_arrange->grid());

    // ---- Reserving a file (projects that store big files separately) ----
    // Neutral rather than amber: this is information, not a warning.
    m_reserveBar->setObjectName(QStringLiteral("reserveBar"));
    m_reserveBar->setAttribute(Qt::WA_StyledBackground);
    m_reserveBar->setStyleSheet(QStringLiteral("#reserveBar { %1 }")
        .arg(Theme::instance().tintedBoxCss(QStringLiteral("color.surface.reservedTint"),
                                            QStringLiteral("alpha.neutralFill"),
                                            QStringLiteral("alpha.neutralBorder"))));
    m_reserveText->setWordWrap(true);
    auto *reserveLayout = new QHBoxLayout(m_reserveBar);
    reserveLayout->setContentsMargins(themeSpace(QStringLiteral("md")), themeSpace(QStringLiteral("sm")),
                                      themeSpace(QStringLiteral("md")), themeSpace(QStringLiteral("sm")));
    reserveLayout->addWidget(m_reserveText, 1);
    reserveLayout->addWidget(m_reserveButton);
    connect(m_reserveButton, &QPushButton::clicked, this, [this] { reserveOrGiveBack(m_currentPath, false); });
    m_reserveBar->hide();

    auto *right = new QWidget(this);
    // The preview is its own raised pane, like the inspector it becomes (docs/ui/06).
    right->setObjectName(QStringLiteral("previewPane"));
    right->setAttribute(Qt::WA_StyledBackground);
    right->setStyleSheet(QStringLiteral("#previewPane { background: %1; border: 1px solid %3; border-radius: %2px; }")
                             .arg(themeColor(QStringLiteral("color.bg.raised")).name())
                             .arg(themeRadius(QStringLiteral("md")))
                             .arg(themeColor(QStringLiteral("color.line.subtle")).name()));
    auto *rightLayout = new QVBoxLayout(right);
    const int pane = themeSpace(QStringLiteral("md"));
    rightLayout->setContentsMargins(pane, pane, pane, pane);
    rightLayout->addWidget(m_decisionButtons);
    rightLayout->addWidget(m_preview, 1);
    m_preview->setDetailsExtra(m_reserveBar);
    m_preview->setProjectFolder([this] { return m_state.root(); }, &m_platform);
    m_preview->setFileVersions(&m_backend);
    m_preview->setFmodLoader([this](const QString &folder, std::function<void(const core::FmodFiles &)> done) {
        onFinished(this, m_backend.loadFmodChanges(folder, core::Snapshot(), std::move(done)), {}, {});
    });
    connect(m_preview, &DiffView::closeRequested, this, [this] {
        m_files->selectionModel()->clear();
        m_currentPath.clear();
        ++m_previewRequest;
        updateDecisionButtons();
        updateReserveBar();
    });

    auto *regions = new RegionSplit(QStringLiteral("changes"), left, right, core::L(QStringLiteral("layout.viewerName")),
                                    settings, this);
    regions->watchList(m_files);
    regions->watchList(m_arrange->grid());
    connect(m_preview, &DiffView::closeRequested, regions, &RegionSplit::dismiss);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_collisionWarning);
    layout->addWidget(m_renameBanner);
    layout->addWidget(regions, 1);

    // ---- State ----
    connect(&m_state, &core::RepositoryState::opened, this, &ChangesView::onOpened);
    connect(&m_state, &core::RepositoryState::statusChanged, this, &ChangesView::onStatusChanged);
    connect(&m_state, &core::RepositoryState::caseMismatchesChanged, this, &ChangesView::updateWarnings);
    connect(&m_model, &core::FileTreeModel::checkedCountChanged, this, &ChangesView::updateCounts);
    connect(&m_model, &QAbstractItemModel::modelReset, this, &ChangesView::onListRebuilt);
    keepSelectionAcrossRebuilds(m_files, &m_model);
    connect(&m_state, &core::RepositoryState::locksChanged, this, &ChangesView::updateReserveBar);
    connect(&m_state, &core::RepositoryState::locksChanged, this, &ChangesView::updateHeldNotice);
    connect(&m_state, &core::RepositoryState::statusChanged, this, &ChangesView::updateHeldNotice);
    connect(&m_state, &core::RepositoryState::statusChanged, this, &ChangesView::updateOtherVersionNotice);
    connect(&m_state, &core::RepositoryState::otherVersionChangesChanged, this, &ChangesView::updateOtherVersionNotice);
    onOpened();
    m_showLeftOut->setChecked(m_settings.showLeftOut());
}

bool ChangesView::focusSearch()
{
    if (!m_search->isVisible())
        return false;
    m_search->setFocus(Qt::ShortcutFocusReason);
    m_search->selectAll();
    return true;
}

ChangesView::~ChangesView()
{
    if (m_draftTimer->isActive())
        saveDraft();
}

void ChangesView::saveDraft()
{
    m_draftTimer->stop();
    core::Drafts::write(m_draftFolder, m_composer->draft());
}

void ChangesView::onOpened()
{
    if (m_draftTimer->isActive())
        saveDraft();
    m_draftFolder = m_state.localFolder();
    m_composer->setDraft(core::Drafts::read(m_draftFolder));
    m_currentPath.clear();
    m_collapsedFolders.clear();
    m_largeFiles = {};
    m_setupHead.clear(); // onStatusChanged() reads the new project's setup
    m_leftOutRules.clear(); // another project leaves out other things; onStatusChanged() asks again
    m_model.setLeftOut({}, {});
    ++m_previewRequest;
    m_preview->showEmpty();
    onStatusChanged();
}

void ChangesView::onStatusChanged()
{
    const bool loaded = m_state.hasStatus();
    // A new snapshot (saved here or brought in) can change which files are stored separately.
    if (m_state.status().headCommit != m_setupHead) {
        m_setupHead = m_state.status().headCommit;
        loadLargeFileSetup();
    }
    const bool hasFiles = !m_model.files().isEmpty();
    if (!loaded && m_state.isOpen())
        m_skeleton->start(core::L(QStringLiteral("changes.lookingChangesMore")));
    else
        m_skeleton->stop();
    // Which of the list and the message is on screen is decided in updateCounts(), because a search
    // that matches nothing is a third case and has its own sentence.
    updateStoredSeparately();
    m_model.setReservingOffered(m_state.status().hasOnlineCopy());
    updateSizes();
    // While deciding about clashing files, finishing happens from the bar at the top instead.
    m_composer->setVisible(hasFiles && !m_state.status().needsDecisions());
    updateWarnings();
    updateDecisionButtons();
    updateReserveBar(); // the project may have gone online, or the file may be gone
    updateCounts();

    // A new or deleted file, or a changed list, can change what is left out.
    if (m_showLeftOut->isChecked() && loaded)
        loadLeftOut();

    // The file may have been edited in another program: refresh its preview quietly.
    if (!m_currentPath.isEmpty() && hasFiles)
        loadPreview(false);
}

void ChangesView::updateWarnings()
{
    const QList<QStringList> collisions = m_state.caseCollisions();
    if (collisions.isEmpty()) {
        m_collisionWarning->hide();
    } else {
        QStringList examples;
        for (const QStringList &group : collisions)
            examples.append(group.join(QStringLiteral(" / ")));
        m_collisionWarning->setText(
            core::L(QStringLiteral("changes.someFileNamesDifferOnlyCapital"), {{QStringLiteral("examples"), examples.join(QStringLiteral(", "))}}));
        m_collisionWarning->show();
    }

    const QList<core::CaseMismatch> mismatches = m_state.caseMismatches();
    if (mismatches.isEmpty()) {
        m_renameBanner->hide();
    } else {
        QStringList examples;
        for (const core::CaseMismatch &mismatch : mismatches.mid(0, 3))
            examples.append(QStringLiteral("\"%1\" → \"%2\"").arg(core::PathUtils::displayPath(mismatch.trackedPath),
                                                                 core::PathUtils::displayPath(mismatch.diskPath)));
        if (mismatches.size() > 3)
            examples.append(core::L(QStringLiteral("changes.countMore"), {{QStringLiteral("count"), mismatches.size() - 3}}));
        m_renameText->setText(core::L(QStringLiteral("changes.changedOnlyCapitalLettersSomeFile"), {{QStringLiteral("examples"), examples.join(QStringLiteral(", "))}}));
        m_renameBanner->show();
    }
}

void ChangesView::setPeople(const QList<core::NotePerson> &people)
{
    m_composer->setPeople(people);
}

void ChangesView::updateCounts()
{
    const int total = int(m_model.files().size());
    const int chosen = m_model.checkedCount();
    m_composer->setFileCounts(chosen, total);
    m_selectAll->setText(QString());
    m_selectAll->setAccessibleName(core::L(QStringLiteral("changes.tickUntickAllFiles")));
    QString summary = total == 0 ? QString()
                                 : core::Ln(QStringLiteral("changes.summary"), total,
                                            {{QStringLiteral("count"), total}, {QStringLiteral("ticked"), chosen}});
    const int toDecide = int(std::count_if(m_model.files().cbegin(), m_model.files().cend(), [](const core::FileChange &file) {
        return file.kind == core::ChangeKind::Conflicted;
    }));
    if (toDecide > 0)
        summary += QStringLiteral(" · ") + core::Ln(QStringLiteral("rail.changed.toDecide"), toDecide, {{QStringLiteral("count"), toDecide}});
    if (summary != m_summary->text())
        m_summary->setText(summary);
    m_selectAll->setEnabled(total > 0 && m_runningActions == 0);
    m_selectAll->setCheckState(chosen == 0 ? Qt::Unchecked : chosen == total ? Qt::Checked : Qt::PartiallyChecked);

    // A search that matches nothing has to say so, rather than showing an empty list that looks
    // like "nothing has changed".
    const bool searching = !m_model.filter().isEmpty();
    const bool nothingMatches = searching && m_model.visibleFileCount() == 0 && total > 0;
    if (nothingMatches) {
        m_emptyState->setFace(MascotFace::Surprised);
        m_emptyState->setText(core::L(QStringLiteral("changes.nothingMatchesSearch"),
                                      {{QStringLiteral("text"), m_model.filter()}}), QString());
    } else if (total == 0) {
        m_emptyState->setFace(MascotFace::Calm);
        m_emptyState->setText(core::L(QStringLiteral("changes.emptyTitle")), core::L(QStringLiteral("changes.emptyBody")));
    }
    const bool waiting = m_skeleton->isLoading();
    m_selectAll->setVisible(total > 0);
    updateSelectionActions();
    // Left-out rows are listed even when nothing has changed, so the eye always shows something.
    const bool leftOutShown = !m_model.leftOut().isEmpty() && m_model.visibleFileCount() > 0;
    const bool listShown = (total > 0 && !nothingMatches) || waiting || leftOutShown;
    m_files->setVisible(listShown);
    m_columns->setVisible(listShown);
    m_table->setVisible(listShown);
    m_emptyState->setVisible(!waiting && !leftOutShown && (total == 0 || nothingMatches));
    m_search->setEnabled(total > 0 || searching || !m_model.leftOut().isEmpty());
    if (m_arrange) {
        m_arrange->setEnabled(total > 0 || searching || !m_model.leftOut().isEmpty());
        m_arrange->setListShown(listShown);
    }
}

void ChangesView::updateSelectionActions()
{
    const QList<core::FileChange> files = selectedFiles();
    const bool anyConflicted = std::any_of(files.cbegin(), files.cend(), [](const core::FileChange &file) {
        return file.kind == core::ChangeKind::Conflicted;
    });
    const bool idle = m_runningActions == 0;
    m_bulkBar->setVisible(files.size() >= 2);
    m_bulkText->setText(core::Ln(QStringLiteral("changes.bulkSelected"), int(files.size()), {{QStringLiteral("count"), files.size()}}));
    m_bulkBar->setEnabled(idle);
    // Deciding happens with the decision buttons, never by throwing one side away here.
    const bool canDiscard = idle && !files.isEmpty() && !anyConflicted;
    m_discardSelected->setEnabled(canDiscard);
    m_discardSelected->setVisible(!m_model.files().isEmpty());
    m_discardDeciding->setEnabled(canDiscard);
    m_discardDeciding->setVisible(!m_model.files().isEmpty() && m_state.status().needsDecisions());
}

void ChangesView::onListRebuilt()
{
    // Open every folder except the ones the user closed.
    m_files->expandAll();
    const auto collapse = [this](const QModelIndex &parent, const auto &self) -> void {
        for (int row = 0; row < m_model.rowCount(parent); ++row) {
            const QModelIndex index = m_model.index(row, 0, parent);
            if (!index.data(core::FileTreeModel::IsFolderRole).toBool())
                continue;
            self(index, self);
            if (m_collapsedFolders.contains(index.data(core::FileTreeModel::PathRole).toString()))
                m_files->collapse(index);
        }
    };
    const QSet<QString> remembered = m_collapsedFolders; // collapse() below would re-add them anyway
    collapse(QModelIndex(), collapse);
    m_collapsedFolders = remembered;

    // Select the same file again if it's still changed, otherwise the first file.
    QModelIndex target = m_model.indexForPath(m_currentPath);
    if (!target.isValid())
        target = firstFile(m_model);
    if (target.isValid()) {
        m_files->scrollTo(target);
        m_files->selectionModel()->setCurrentIndex(target, QItemSelectionModel::ClearAndSelect);
        return;
    }
    m_currentPath.clear();
    ++m_previewRequest;
    m_preview->showEmpty();
}

void ChangesView::onCurrentChanged(const QModelIndex &current)
{
    if (!current.isValid())
        return; // cleared by a list rebuild; onListRebuilt() decides what to show
    if (current.data(core::FileTreeModel::FmodProjectRole).toBool()) {
        m_currentPath.clear();
        updateLeftOutBar();
        showFmodProject(current.data(core::FileTreeModel::PathRole).toString());
        updateReserveBar();
        return;
    }
    if (current.data(core::FileTreeModel::IsFolderRole).toBool()) {
        m_currentPath.clear();
        updateLeftOutBar();
        ++m_previewRequest;
        QStringList inside;
        for (const core::FileChange &file : m_model.filesUnder(current))
            inside.append(file.path);
        m_preview->showFolder(current.data(core::FileTreeModel::PathRole).toString(),
                              current.data(core::FileTreeModel::FileCountRole).toInt(), inside);
        updateReserveBar();
        return;
    }
    const QString path = current.data(core::FileTreeModel::PathRole).toString();
    const bool changed = path != m_currentPath;
    m_currentPath = path;
    if (m_selection)
        m_selection->setFile({core::FileSelection::Context::WorkingCopy, QString(), path});
    m_preview->setPath(path);
    updateDecisionButtons();
    updateReserveBar();
    updateLeftOutBar();
    loadPreview(changed);
}

void ChangesView::showFmodProject(const QString &metadataFolder)
{
    const int request = ++m_previewRequest;
    m_preview->showFmodProject(metadataFolder);
    QPointer<ChangesView> self(this);
    core::GitOperation *operation = m_backend.loadFmodChanges(metadataFolder, core::Snapshot(), [self, request](const core::FmodFiles &files) {
        if (self && request == self->m_previewRequest)
            self->m_preview->showFmodChanges(files, filePaths(self->m_model.files()), &self->m_backend);
    }, this);
    onFinished(this, operation, {}, [this, request](const core::UserFacingError &error) {
        if (error.isError() && request == m_previewRequest)
            m_preview->showMessage(error.title(), error.message());
    });
}

void ChangesView::loadLargeFileSetup()
{
    if (!m_state.isOpen())
        return;
    QPointer<ChangesView> self(this);
    m_backend.loadLargeFileSetup([self](const core::LargeFileSetup &setup) {
        if (!self)
            return;
        self->m_largeFiles = setup;
        self->updateStoredSeparately();
        self->updateReserveBar();
    });
}

void ChangesView::updateStoredSeparately()
{
    // Which of the changed files this project keeps alongside itself rather than inside its history.
    // The list marks them, because saving one behaves differently and people should not have to
    // remember which kinds they set up.
    QSet<QString> stored;
    for (const core::FileChange &file : m_model.files()) {
        if (core::LargeFileTypes::matches(file.path, m_largeFiles.trackedPatterns))
            stored.insert(file.path);
    }
    m_model.setStoredSeparately(std::move(stored));
}

void ChangesView::updateSizes()
{
    const QList<core::FileChange> &files = m_model.files();
    QHash<QString, qint64> sizes;
    QHash<QString, QDateTime> changed;
    if (files.size() <= kMaxSizedFiles) {
        sizes.reserve(files.size());
        changed.reserve(files.size());
        const QString root = m_state.root();
        for (const core::FileChange &file : files) {
            if (file.kind == core::ChangeKind::Deleted)
                continue;
            const QFileInfo info(core::PathUtils::absolutePath(root, file.path));
            if (info.isFile()) {
                sizes.insert(file.path, info.size());
                changed.insert(file.path, info.lastModified());
            }
        }
    }
    m_model.setSizes(std::move(sizes));
    m_model.setModifiedTimes(std::move(changed));
}

void ChangesView::showDecisionFor(const QModelIndex &index, const QPoint &globalPosition)
{
    m_files->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
    if (!m_decisionButtons->isVisible())
        return;
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setToolTipsVisible(true);
    for (QPushButton *choice : std::as_const(m_decisionChoices)) {
        if (!choice) {
            menu->addSeparator();
            continue;
        }
        QAction *action = menu->addAction(choice->text());
        action->setToolTip(choice->toolTip());
        action->setEnabled(choice->isEnabled());
        connect(action, &QAction::triggered, choice, &QPushButton::click);
    }
    menu->popup(globalPosition);
}

void ChangesView::updateReserveBar()
{
    // Reserving only means something for the big files the whole team shares through the online
    // copy -- but a file that is already reserved always shows, so it can be given back.
    const core::FileLock *lock = core::lockFor(m_state.locks(), m_currentPath);
    const bool possible = m_state.status().hasOnlineCopy() && !m_currentPath.isEmpty()
        && (lock != nullptr || core::LargeFileTypes::matches(m_currentPath, m_largeFiles.trackedPatterns));
    m_reserveBar->setVisible(possible);
    if (!possible)
        return;

    const QString name = core::PathUtils::displayPath(m_currentPath);
    if (!lock) {
        m_reserveText->setText(core::L(QStringLiteral("changes.nobodyHasReservedNameReserveWhile"), {{QStringLiteral("name"), name}}));
        m_reserveButton->setText(core::L(QStringLiteral("changes.reserveFile")));
        m_reserveButton->setEnabled(m_runningActions == 0);
        m_reserveButton->show();
    } else if (lock->mine) {
        m_reserveText->setText(core::L(QStringLiteral("changes.reservedNameGiveBackWhenYoure"), {{QStringLiteral("name"), name}}));
        m_reserveButton->setText(core::L(QStringLiteral("changes.giveBack")));
        m_reserveButton->setEnabled(m_runningActions == 0);
        m_reserveButton->show();
    } else {
        m_reserveText->setText(core::L(QStringLiteral("changes.personWorkingNameRightNowStill"), {{QStringLiteral("person"), lock->owner}, {QStringLiteral("name"), name}}));
        m_reserveButton->hide();
    }
}

void ChangesView::reserveOrGiveBack(const QString &path, bool fromRow)
{
    if (path.isEmpty() || m_runningActions > 0)
        return;
    const core::FileLock *lock = core::lockFor(m_state.locks(), path);
    if (fromRow || path != m_currentPath) {
        whenSucceeded(this, lock && lock->mine ? m_backend.unlockFile(path) : m_backend.lockFile(path), [] {});
        return;
    }
    const bool giveBack = lock && lock->mine;
    setActionRunning(true);
    // Never shown as done before the server agrees (docs/ui/08 §3).
    m_reserveButton->setText(core::L(giveBack ? QStringLiteral("changes.givingBack") : QStringLiteral("changes.reserving")));
    core::GitOperation *operation = giveBack ? m_backend.unlockFile(path) : m_backend.lockFile(path);
    onFinished(this, operation, [this] {
        setActionRunning(false);
        updateReserveBar();
    }, [this](const core::UserFacingError &error) {
        setActionRunning(false);
        updateReserveBar();
        if (error.isError()) {
            m_reserveText->setText(error.code.isEmpty() ? error.title()
                                                        : core::L(QStringLiteral("changes.reserveFailed"),
                                                                  {{QStringLiteral("problem"), error.title()}, {QStringLiteral("code"), error.code}}));
        }
    });
}

void ChangesView::updateHeldNotice()
{
    const QList<core::FileChange> &files = m_state.status().files;
    const QStringList held = core::lockedByOthers(files, m_state.locks());
    // A file no longer held or changed asks again the next time.
    for (auto it = m_keptAnyway.begin(); it != m_keptAnyway.end();) {
        it = held.contains(*it) ? std::next(it) : m_keptAnyway.erase(it);
    }
    QStringList shown;
    for (const QString &path : held) {
        if (!m_keptAnyway.contains(path))
            shown.append(path);
    }
    if (shown.isEmpty()) {
        m_heldNotice->hide();
        return;
    }
    if (shown.size() == 1) {
        const core::FileLock *lock = core::lockFor(m_state.locks(), shown.first());
        m_heldNotice->setText(core::L(QStringLiteral("changes.heldOne"),
                                      {{QStringLiteral("person"), lock ? lock->owner : QString()},
                                       {QStringLiteral("file"), QFileInfo(shown.first()).fileName()}}));
    } else {
        m_heldNotice->setText(core::L(QStringLiteral("changes.heldMany"), {{QStringLiteral("count"), int(shown.size())}}));
    }
    m_heldNotice->clearButtons();
    // A renamed file is held under its old name; putting it aside takes both names.
    QStringList paths;
    for (const core::FileChange &file : files) {
        if (shown.contains(file.path) || shown.contains(file.originalPath)) {
            paths.append(file.path);
            if (!file.originalPath.isEmpty())
                paths.append(file.originalPath);
        }
    }
    QPushButton *putAside = m_heldNotice->addButton(core::Ln(QStringLiteral("changes.heldPutAside"), int(shown.size())));
    connect(putAside, &QPushButton::clicked, this, [this, paths] {
        m_heldNotice->hide();
        whenSucceeded(this, m_backend.putAsideFiles(paths), [] {});
    });
    QPushButton *keep = m_heldNotice->addButton(core::Ln(QStringLiteral("changes.heldKeep"), int(shown.size())));
    connect(keep, &QPushButton::clicked, this, [this, shown] {
        for (const QString &path : shown)
            m_keptAnyway.insert(path);
        m_heldNotice->hide();
    });
    m_heldNotice->show();
}

void ChangesView::updateOtherVersionNotice()
{
    const QString dismissedFile = QDir(m_state.localFolder()).filePath(QString(core::OtherVersionChanges::kDismissedFile));
    QFile record(dismissedFile);
    const QSet<QString> dismissed = core::OtherVersionChanges::readDismissed(record.open(QIODevice::ReadOnly) ? record.readAll() : QByteArray());
    record.close();
    const QList<core::OtherVersionChange> shown = m_state.status().needsDecisions()
        ? QList<core::OtherVersionChange>()
        : core::OtherVersionChanges::toWarn(m_state.otherVersionChanges(), m_state.status().files, dismissed);
    if (shown.isEmpty()) {
        m_otherVersionNotice->hide();
        return;
    }
    // The newest change leads: its version is the one offered to bring in.
    const core::OtherVersionChange &first = *std::max_element(shown.cbegin(), shown.cend(),
        [](const core::OtherVersionChange &a, const core::OtherVersionChange &b) { return a.when < b.when; });
    const QDateTime now = QDateTime::currentDateTime();
    QStringList lines;
    for (const core::OtherVersionChange &change : shown)
        lines.append(core::PathUtils::displayPath(change.path) + QStringLiteral(": ") + core::OtherVersionChanges::describe(change, now));
    if (shown.size() == 1) {
        const QString person = first.person.isEmpty() ? core::L(QStringLiteral("common.someoneElse")) : first.person;
        m_otherVersionNotice->setText(core::L(QStringLiteral("otherVersions.noticeOne"),
                                              {{QStringLiteral("person"), person},
                                               {QStringLiteral("file"), QFileInfo(first.path).fileName()},
                                               {QStringLiteral("version"), first.version},
                                               {QStringLiteral("when"), core::OtherVersionChanges::howLongAgo(first.when, now)}}));
    } else {
        m_otherVersionNotice->setText(core::Ln(QStringLiteral("otherVersions.noticeMany"), int(shown.size())));
    }
    m_otherVersionNotice->setToolTip(lines.join(QLatin1Char('\n')));
    m_otherVersionNotice->clearButtons();
    const QString source = first.online ? m_state.server() + QLatin1Char(':') + first.version : first.version;
    QPushButton *bringIn = m_otherVersionNotice->addButton(core::L(QStringLiteral("otherVersions.bringInFirst"),
                                                                   {{QStringLiteral("version"), first.version}}));
    connect(bringIn, &QPushButton::clicked, this, [this, source, version = first.version] {
        m_otherVersionNotice->hide();
        emit bringInRequested(source, version);
    });
    QStringList keys;
    for (const core::OtherVersionChange &change : shown)
        keys.append(core::OtherVersionChanges::dismissKey(change.version, change.path));
    QPushButton *dismiss = m_otherVersionNotice->addButton(core::L(QStringLiteral("otherVersions.dismiss")));
    connect(dismiss, &QPushButton::clicked, this, [this, dismissedFile, dismissed, keys] {
        QSet<QString> all = dismissed;
        for (const QString &key : keys)
            all.insert(key);
        QDir().mkpath(QFileInfo(dismissedFile).absolutePath());
        QFile out(dismissedFile);
        if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
            out.write(core::OtherVersionChanges::dismissedRecord(all));
        m_otherVersionNotice->hide();
    });
    m_otherVersionNotice->show();
}

void ChangesView::offerSavingTheRest(const QString &message, const QList<core::FileChange> &files, const core::UserFacingError &error)
{
    const QStringList reserved = core::lockedByOthers(files, m_state.locks());
    QList<core::FileChange> rest;
    for (const core::FileChange &file : files) {
        if (!reserved.contains(file.path))
            rest.append(file);
    }
    m_saveNotice->setText(error.title() + QLatin1Char(' ') + core::Ln(QStringLiteral("changes.otherFilesCanBeSaved"), int(rest.size())));
    m_saveNotice->clearButtons();
    if (!rest.isEmpty()) {
        QPushButton *saveRest = m_saveNotice->addButton(core::Ln(QStringLiteral("changes.saveTheOthers"), int(rest.size())));
        connect(saveRest, &QPushButton::clicked, this, [this, message, rest] { saveFiles(message, rest); });
    }
    connect(m_saveNotice->addButton(core::L(QStringLiteral("project.ok"))), &QPushButton::clicked, m_saveNotice, &QWidget::hide);
    m_saveNotice->show();
}

void ChangesView::loadPreview(bool pathChanged)
{
    const auto &files = m_model.files();
    const auto it = std::find_if(files.cbegin(), files.cend(),
                                 [this](const core::FileChange &file) { return file.path == m_currentPath; });
    if (it == files.cend()) {
        // A left-out file previews as the file it is on disk; a whole left-out folder as a folder.
        if (!m_leftOutRules.contains(m_currentPath))
            return;
        const int request = ++m_previewRequest;
        if (m_leftOutRules.value(m_currentPath).path.endsWith(QLatin1Char('/'))) {
            m_preview->showFolder(m_currentPath, 0);
            return;
        }
        if (pathChanged)
            m_preview->showLoading();
        QPointer<ChangesView> self(this);
        const core::FileChange asNew{m_currentPath, QString(), core::ChangeKind::New};
        core::GitOperation *operation = m_backend.loadDiff(asNew, [self, request](const core::FileDiff &diff) {
            if (!self || request != self->m_previewRequest)
                return;
            core::FileDiff shown = diff;
            shown.file.kind = core::ChangeKind::LeftOut;
            self->m_preview->showDiff(shown);
        }, this);
        onFinished(this, operation, {}, [this, request](const core::UserFacingError &error) {
            if (error.isError() && request == m_previewRequest)
                m_preview->showFailed(error.title(), error.message(), error.code);
        });
        return;
    }

    const int request = ++m_previewRequest;
    if (pathChanged)
        m_preview->showLoading();

    QPointer<ChangesView> self(this);
    const QString mineLabel = yoursLabel();
    const QString otherLabel = theirsLabel();
    core::GitOperation *operation = m_backend.loadDiff(*it, [self, request, mineLabel, otherLabel](const core::FileDiff &diff) {
        if (!self || request != self->m_previewRequest)
            return;
        core::FileDiff labelled = diff;
        if (!labelled.beforeLabel.isEmpty()) {
            labelled.beforeLabel = mineLabel;
            labelled.afterLabel = otherLabel;
        }
        self->m_preview->showDiff(labelled);
    }, this);
    onFinished(this, operation, {}, [this, request](const core::UserFacingError &error) {
        if (error.isError() && request == m_previewRequest)
            m_preview->showFailed(error.title(), error.message(), error.code);
    });
}

void ChangesView::save(const QString &message, bool andSync)
{
    m_syncAfterSave = andSync;
    QList<core::FileChange> files = m_model.checkedFiles();
    if (!checkForSecrets(files))
        return;
    // A file too big to store the normal way is refused by the online service later, when the
    // person has long forgotten about it. Say so now, while a tick is all it takes to fix. Setting
    // it up saves its own snapshot and rebuilds the list, which is why the ticks are kept here.
    offerBigFileStorage(files);
    saveFiles(message, files);
}

void ChangesView::saveFiles(const QString &message, const QList<core::FileChange> &files)
{
    m_saveNotice->hide();
    setActionRunning(true);
    m_composer->setSaving(true);
    onFinished(this, m_backend.saveSnapshot(message, files, m_composer->note(), m_composer->noteMentions(), m_composer->chosenTags()),
        [this] {
            m_composer->setSaving(false);
            m_composer->clearMessage();
            m_composer->clearChosenTags();
            setActionRunning(false);
            if (m_syncAfterSave) {
                m_syncAfterSave = false;
                emit syncRequested();
            }
        },
        [this, message, files](const core::UserFacingError &error) {
            m_composer->setSaving(false);
            setActionRunning(false);
            if (error.id == QLatin1StringView("guard_oneFileReserved") || error.id == QLatin1StringView("guard_manyFilesReserved")) {
                offerSavingTheRest(message, files, error);
            } else if (error.kind == core::UserFacingError::Kind::IdentityMissing) {
                askForIdentityThenSave(message);
            } else if (error.kind == core::UserFacingError::Kind::NeedsNewVersion) {
                // Saving while visiting an old snapshot: start a version there first, then save.
                const QString name = VersionNameDialog::ask(this, core::L(QStringLiteral("changes.startNewVersion")),
                    core::L(QStringLiteral("changes.youreLookingOldSnapshotSavingHere")),
                    QStringLiteral("new-version"), core::L(QStringLiteral("changes.startVersionSave")));
                if (!name.isEmpty())
                    whenSucceeded(this, m_backend.createVersion(name), [this, message] { save(message, m_syncAfterSave); });
            }
            else if (error.isError()) {
                ErrorDialog::showError(error, this);
            }
        });
}

// Warns when any of `files` seems to hold a password or a key, before a snapshot shares it with
// everyone who can see the project. Leaving those out takes them off `files`. False means save nothing.
bool ChangesView::checkForSecrets(QList<core::FileChange> &files)
{
    if (!m_state.isOpen())
        return true;
    QStringList paths;
    for (const core::FileChange &file : files) {
        if (file.kind != core::ChangeKind::Deleted)
            paths.append(file.path);
    }
    const QList<core::SecretFinding> findings = core::SecretScan::scanFiles(m_state.root(), paths);
    if (findings.isEmpty())
        return true;

    const QStringList risky = core::SecretScan::pathsOf(findings);
    QList<core::FileChange> rest;
    for (const core::FileChange &file : files) {
        if (!risky.contains(file.path))
            rest.append(file);
    }
    switch (SecretWarningDialog::ask(findings, !rest.isEmpty(), this)) {
    case SecretWarningDialog::Choice::GoBack:
        return false;
    case SecretWarningDialog::Choice::LeaveOut:
        files = rest;
        return true;
    case SecretWarningDialog::Choice::SaveAnyway:
        return true;
    }
    return false;
}

// Offers to store the big ones among `files` alongside the project, before they go into a snapshot
// the normal way and the online service refuses them later.
void ChangesView::offerBigFileStorage(const QList<core::FileChange> &files)
{
    if (!m_largeFiles.available || !m_state.isOpen())
        return; // without Git LFS there is nothing to offer

    QList<core::OversizeFile> sizes;
    for (const core::FileChange &file : files) {
        if (file.kind == core::ChangeKind::Deleted)
            continue;
        const QFileInfo info(core::PathUtils::absolutePath(m_state.root(), file.path));
        if (info.isFile())
            sizes.append(core::OversizeFile{file.path, info.size()});
    }

    const QList<core::OversizeFile> big = core::BigFiles::tooBigForSnapshot(sizes, m_largeFiles.trackedPatterns);
    const core::BigFileFix fix = core::BigFiles::fixFor(big, m_largeFiles.trackedPatterns);
    if (fix.add.isEmpty())
        return;
    BigFileOfferDialog::offer(m_backend, BigFileOfferDialog::Moment::BeforeSaving, fix, this);
}

void ChangesView::askForIdentityThenSave(const QString &message)
{
    auto current = std::make_shared<core::Identity>();
    whenSucceeded(this, m_backend.readIdentity([current](const core::Identity &identity) { *current = identity; }),
                  [this, current, message] {
        IdentityDialog dialog(*current, this);
        if (dialog.exec() != QDialog::Accepted)
            return;
        // Saved for the active profile, which every git command then uses (GitIdentity).
        Profile::instance().saveIdentity(Profile::instance().active().label, dialog.identity().name, dialog.identity().email);
        save(message, m_syncAfterSave);
    });
}

void ChangesView::confirmAndDiscard(const QList<core::FileChange> &files)
{
    if (files.isEmpty())
        return;
    const QString what = files.size() == 1 ? QStringLiteral("\"%1\"").arg(core::PathUtils::displayPath(files.first().path))
                                           : core::L(QStringLiteral("changes.countFiles"), {{QStringLiteral("count"), files.size()}});
    QMessageBox box(QMessageBox::Warning, core::L(QStringLiteral("changes.discardChangesQuestion")),
                    core::L(QStringLiteral("changes.putFilesBackWayLastSnapshotQuestion"), {{QStringLiteral("files"), what}}), QMessageBox::Cancel, this);
    box.setInformativeText(core::L(QStringLiteral("changes.giteaseKeepsSafetyBackupCurrentVersion")));
    QPushButton *discard = box.addButton(core::L(QStringLiteral("changes.discardChanges")), QMessageBox::DestructiveRole);
    markTourAnchor(discard, QStringLiteral("dialog.ok"));
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() != discard)
        return;

    setActionRunning(true);
    auto backupRef = std::make_shared<QString>();
    const QString undoText = files.size() == 1 ? core::L(QStringLiteral("changes.discardedChangesFile"), {{QStringLiteral("file"), core::PathUtils::displayPath(files.first().path)}})
                                               : core::L(QStringLiteral("changes.discardedChangesCountFiles"), {{QStringLiteral("count"), files.size()}});
    onFinished(this, m_backend.discardChanges(files, [backupRef](const QString &ref) { *backupRef = ref; }),
               [this, backupRef, undoText, paths = discardedPaths(files)] {
                   setActionRunning(false);
                   offerBringBack(undoText, *backupRef, paths);
               },
               [this](const core::UserFacingError &error) {
                   setActionRunning(false);
                   if (error.isError())
                       ErrorDialog::showError(error, this);
               });
}

void ChangesView::putAside()
{
    setActionRunning(true);
    auto ref = std::make_shared<QString>();
    const int count = int(m_model.files().size());
    const QString undoText = count == 1 ? core::L(QStringLiteral("changes.putChangedFileAside")) : core::L(QStringLiteral("changes.putCountChangedFilesAside"), {{QStringLiteral("count"), count}});
    onFinished(this, m_backend.putAside([ref](const QString &created) { *ref = created; }),
               [this, ref, undoText] {
                   setActionRunning(false);
                   offerBringBack(undoText, *ref);
               },
               [this](const core::UserFacingError &error) {
                   setActionRunning(false);
                   if (error.isError())
                       ErrorDialog::showError(error, this);
               });
}

void ChangesView::offerBringBack(const QString &message, const QString &ref, const QStringList &paths)
{
    if (!m_undo || ref.isEmpty())
        return;
    m_undo(message, [this, ref, paths] {
        const QList<core::PutAsideEntry> &entries = m_state.putAside();
        const auto entry = std::find_if(entries.cbegin(), entries.cend(),
                                        [&](const core::PutAsideEntry &candidate) { return candidate.ref == ref; });
        if (entry != entries.cend())
            BringBackDialog::bringBack(this, m_backend, *entry, paths, m_undo);
    });
}

void ChangesView::updateDecisionButtons()
{
    const core::RepoStatus &status = m_state.status();
    const auto &files = m_model.files();
    const auto current = std::find_if(files.cbegin(), files.cend(),
                                      [this](const core::FileChange &file) { return file.path == m_currentPath; });
    const bool conflicted = current != files.cend() && current->kind == core::ChangeKind::Conflicted;
    m_decisionButtons->setVisible(conflicted);
    if (!conflicted)
        return;

    if (!status.pendingBringBack.isEmpty()) {
        m_decisionText->setText(core::L(QStringLiteral("changes.putAsideWorkSavedFilesBothQuestion"), {{QStringLiteral("file"), core::PathUtils::displayPath(m_currentPath)}}));
        m_keepMine->setText(core::L(QStringLiteral("changes.keepSavedVersion")));
        m_keepTheirs->setText(core::L(QStringLiteral("changes.keepPutAsideWork")));
    } else if (!status.syncVersion.isEmpty()) {
        m_decisionText->setText(core::L(QStringLiteral("changes.someoneElseBothChangedFileSince"), {{QStringLiteral("file"), core::PathUtils::displayPath(m_currentPath)}}));
        m_keepMine->setText(core::L(QStringLiteral("changes.keepYours")));
        m_keepTheirs->setText(core::L(QStringLiteral("changes.keepOnlineOne")));
    } else {
        const QString other = status.bringInVersion.isEmpty() ? core::L(QStringLiteral("changes.otherVersion"))
                                                              : QStringLiteral("\"%1\"").arg(status.bringInVersion);
        m_decisionText->setText(core::L(QStringLiteral("changes.sideBothChangedFileDoWantQuestion"), {{QStringLiteral("side"), other}, {QStringLiteral("file"), core::PathUtils::displayPath(m_currentPath)}}));
        m_keepMine->setText(core::L(QStringLiteral("changes.keepYours")));
        m_keepTheirs->setText(status.bringInVersion.isEmpty() ? core::L(QStringLiteral("changes.keepTheirs")) : core::L(QStringLiteral("changes.keepSide"), {{QStringLiteral("side"), other}}));
    }
}

void ChangesView::decide(core::ConflictChoice choice)
{
    if (m_currentPath.isEmpty())
        return;
    setActionRunning(true);
    onFinished(this, m_backend.resolveConflict(m_currentPath, choice), [this] { setActionRunning(false); },
               [this](const core::UserFacingError &error) {
                   setActionRunning(false);
                   if (error.isError())
                       ErrorDialog::showError(error, this);
               });
}

QString ChangesView::yoursLabel() const
{
    return m_state.status().pendingBringBack.isEmpty() ? core::L(QStringLiteral("changes.yours")) : core::L(QStringLiteral("changes.savedVersion"));
}

QString ChangesView::theirsLabel() const
{
    const core::RepoStatus &status = m_state.status();
    if (!status.pendingBringBack.isEmpty())
        return core::L(QStringLiteral("changes.putAsideWork"));
    if (!status.syncVersion.isEmpty())
        return core::L(QStringLiteral("changes.onlineVersion"));
    return status.bringInVersion.isEmpty() ? core::L(QStringLiteral("changes.theirs")) : QStringLiteral("\"%1\"").arg(status.bringInVersion);
}

void ChangesView::openMergeEditor()
{
    if (m_currentPath.isEmpty())
        return;
    MergeEditorDialog dialog(m_backend, m_currentPath, yoursLabel(), theirsLabel(), this);
    connect(&dialog, &MergeEditorDialog::notText, this, [this] {
        QMessageBox::information(this, core::L(QStringLiteral("changes.fileCantCombinedLineByLine")),
                                 core::L(QStringLiteral("changes.onlyTextFilesCombinedLineBy")));
    });
    dialog.exec();
}

void ChangesView::includeCaseRenames()
{
    setActionRunning(true);
    onFinished(this, m_backend.includeCaseRenames(m_state.caseMismatches()), [this] { setActionRunning(false); },
               [this](const core::UserFacingError &error) {
                   setActionRunning(false);
                   if (error.isError())
                       ErrorDialog::showError(error, this);
               });
}

void ChangesView::showContextMenu(const QPoint &position)
{
    showContextMenuIn(m_files, position);
}

void ChangesView::showContextMenuIn(QAbstractItemView *view, const QPoint &position)
{
    const QModelIndex at = view->indexAt(position);
    if (at.isValid() && at.data(core::FileTreeModel::KindRole).toInt() == int(core::ChangeKind::LeftOut)) {
        showLeftOutMenu(at.data(core::FileTreeModel::PathRole).toString(), view->viewport()->mapToGlobal(position));
        return;
    }
    const QList<core::FileChange> files = selectedFiles();
    if (files.isEmpty())
        return;
    const bool anyConflicted = std::any_of(files.cbegin(), files.cend(), [](const core::FileChange &file) {
        return file.kind == core::ChangeKind::Conflicted;
    });

    QMenu menu(this);
    // Ticking a whole selection at once is what multi-select is for; doing it row by row is the
    // thing people give up on.
    QAction *tick = menu.addAction(themeIcon(QStringLiteral("check")),
                                   core::L(QStringLiteral("changes.tickSelected")));
    QAction *untick = menu.addAction(themeIcon(QStringLiteral("close")),
                                     core::L(QStringLiteral("changes.untickSelected")));
    tick->setEnabled(m_runningActions == 0);
    untick->setEnabled(m_runningActions == 0);
    menu.addSeparator();

    QAction *discard = menu.addAction(themeIcon(QStringLiteral("discard")),
                                      files.size() == 1 ? core::L(QStringLiteral("changes.discardChangesMore"))
                                                        : core::L(QStringLiteral("changes.discardChangesCountFilesMore"), {{QStringLiteral("count"), files.size()}}));
    discard->setEnabled(m_runningActions == 0 && !anyConflicted);

    const QModelIndex clicked = view->indexAt(position);
    const QString clickedPath = clicked.isValid() ? clicked.data(core::FileTreeModel::PathRole).toString() : QString();
    const QString absolute = core::PathUtils::absolutePath(m_state.root(), clickedPath);
    QAction *open = menu.addAction(themeIcon(QStringLiteral("edit-file")),
                                   core::L(QStringLiteral("changes.openSelectedFile")));
    open->setEnabled(clicked.isValid() && QFileInfo(absolute).isFile());
    QAction *editHere = menu.addAction(themeIcon(QStringLiteral("edit-file")), core::L(QStringLiteral("changes.editHereMore")));
    editHere->setToolTip(core::L(QStringLiteral("changes.editHereHint")));
    editHere->setEnabled(clicked.isValid() && QFileInfo(absolute).isFile());
    QAction *reveal = menu.addAction(themeIcon(QStringLiteral("open-folder")),
                                     core::L(QStringLiteral("changes.showFolder")));
    reveal->setEnabled(clicked.isValid() && QFileInfo::exists(absolute));

    if (clicked.isValid() && !clicked.data(core::FileTreeModel::IsFolderRole).toBool())
        addReserveAction(menu, core::lockFor(m_state.locks(), clickedPath), m_model.isReservable(clickedPath), m_runningActions == 0,
                         [this, clickedPath] { reserveOrGiveBack(clickedPath, true); });
    if (clicked.isValid() && !anyConflicted) {
        const bool isFolder = clicked.data(core::FileTreeModel::IsFolderRole).toBool();
        const auto kind = static_cast<core::ChangeKind>(clicked.data(core::FileTreeModel::KindRole).toInt());
        const bool saved = !isFolder && kind != core::ChangeKind::New;
        menu.addSeparator();
        addLeaveOutMenu(menu, clickedPath, isFolder, saved);
    }

    QAction *chosen = menu.exec(view->viewport()->mapToGlobal(position));
    if (chosen == discard)
        confirmAndDiscard(files);
    else if (chosen == reveal)
        m_platform.revealInFileManager(absolute);
    else if (chosen == open)
        openOnDisk(this, &m_state, absolute);
    else if (chosen == editHere)
        openInEditor(clickedPath);
    else if (chosen == tick || chosen == untick)
        setChecked(files, chosen == tick);
}

void ChangesView::openInEditor(const QString &path)
{
    openInTextEditor(this, m_backend, path);
}

void ChangesView::addCardActions(QMenu &menu)
{
    QAction *aside = menu.addAction(themeIcon(QStringLiteral("put-aside")), core::L(QStringLiteral("composer.putAside")));
    aside->setEnabled(m_runningActions == 0 && !m_model.files().isEmpty() && !m_state.status().needsDecisions());
    connect(aside, &QAction::triggered, this, &ChangesView::putAside);
    QAction *folder = menu.addAction(themeIcon(QStringLiteral("open-folder")), core::L(QStringLiteral("project.openProjectFolder")));
    folder->setEnabled(m_state.isOpen());
    connect(folder, &QAction::triggered, this, [this] { m_platform.revealInFileManager(m_state.root()); });
}

void ChangesView::refreshTags()
{
    m_composer->refreshTags();
}

void ChangesView::setAdvancedMode(bool advanced)
{
    m_composer->setAdvanced(advanced);
}

void ChangesView::setLeftOutShown(bool shown)
{
    m_showLeftOut->setIconName(shown ? QStringLiteral("eye") : QStringLiteral("eye-off"));
    m_showLeftOut->setToolTip(core::L(shown ? QStringLiteral("changes.hideLeftOutHint") : QStringLiteral("changes.showLeftOutHint")));
    if (!shown) {
        m_leftOutRules.clear();
        m_model.setLeftOut({}, {});
        updateLeftOutBar();
        updateCounts();
        return;
    }
    loadLeftOut();
}

void ChangesView::loadLeftOut()
{
    if (!m_state.isOpen())
        return;
    if (m_leftOutLoading) {
        m_leftOutStale = true;
        return;
    }
    m_leftOutLoading = true;
    QPointer<ChangesView> self(this);
    core::GitOperation *operation = m_backend.loadLeftOut([self](const QList<core::LeftOutMatch> &matches) {
        if (!self || !self->m_showLeftOut->isChecked())
            return;
        QList<core::FileChange> entries;
        QSet<QString> folders;
        self->m_leftOutRules.clear();
        for (const core::LeftOutMatch &match : matches) {
            QString path = match.path;
            const bool folder = path.endsWith(QLatin1Char('/'));
            while (path.endsWith(QLatin1Char('/')))
                path.chop(1);
            if (path.isEmpty())
                continue;
            entries.append({path, QString(), core::ChangeKind::LeftOut});
            if (folder)
                folders.insert(path);
            self->m_leftOutRules.insert(path, match);
        }
        self->m_model.setLeftOut(std::move(entries), std::move(folders));
        self->updateLeftOutBar();
        self->updateCounts();
    });
    onFinished(this, operation, [this] {
        m_leftOutLoading = false;
        if (m_leftOutStale) {
            m_leftOutStale = false;
            loadLeftOut();
        }
    }, [this](const core::UserFacingError &) { m_leftOutLoading = false; });
}

void ChangesView::updateLeftOutBar()
{
    const auto rule = m_leftOutRules.constFind(m_currentPath);
    if (rule == m_leftOutRules.constEnd() || !m_showLeftOut->isChecked()) {
        m_leftOutBar->hide();
        return;
    }
    const bool inProject = core::IgnoreList::isProjectList(rule->listPath);
    m_leftOutBar->setText(core::L(inProject ? QStringLiteral("changes.leftOutBy") : QStringLiteral("changes.leftOutByComputer"),
                                  {{QStringLiteral("rule"), rule->pattern}, {QStringLiteral("list"), rule->listPath}}));
    m_leftOutBar->clearButtons();
    const QString path = m_currentPath;
    QPushButton *justThis = m_leftOutBar->addButton(core::L(QStringLiteral("changes.bringBackThis")));
    justThis->setToolTip(core::L(QStringLiteral("changes.bringBackThisHint")));
    connect(justThis, &QPushButton::clicked, this, [this, path] { bringBackLeftOut(path, false); });
    QPushButton *whole = m_leftOutBar->addButton(core::L(QStringLiteral("changes.bringBackRule"), {{QStringLiteral("rule"), rule->pattern}}));
    whole->setToolTip(core::L(QStringLiteral("changes.bringBackRuleHint")));
    whole->setEnabled(inProject);
    connect(whole, &QPushButton::clicked, this, [this, path] { bringBackLeftOut(path, true); });
    m_leftOutBar->show();
}

void ChangesView::showLeftOutMenu(const QString &path, const QPoint &globalPosition)
{
    const auto rule = m_leftOutRules.constFind(path);
    if (rule == m_leftOutRules.constEnd())
        return;
    const bool idle = m_runningActions == 0;
    const QString absolute = core::PathUtils::absolutePath(m_state.root(), path);
    QMenu menu(this);
    menu.setToolTipsVisible(true);
    QAction *justThis = menu.addAction(themeIcon(QStringLiteral("eye")), core::L(QStringLiteral("changes.bringBackThis")));
    justThis->setToolTip(core::L(QStringLiteral("changes.bringBackThisHint")));
    justThis->setEnabled(idle);
    QAction *whole = menu.addAction(themeIcon(QStringLiteral("eye")),
                                    core::L(QStringLiteral("changes.bringBackRule"), {{QStringLiteral("rule"), rule->pattern}}));
    whole->setToolTip(core::L(QStringLiteral("changes.bringBackRuleHint")));
    whole->setEnabled(idle && core::IgnoreList::isProjectList(rule->listPath));
    menu.addSeparator();
    QAction *open = menu.addAction(themeIcon(QStringLiteral("edit-file")), core::L(QStringLiteral("changes.openSelectedFile")));
    open->setEnabled(QFileInfo(absolute).isFile());
    QAction *reveal = menu.addAction(themeIcon(QStringLiteral("open-folder")), core::L(QStringLiteral("changes.showFolder")));
    reveal->setEnabled(QFileInfo::exists(absolute));

    QAction *chosen = menu.exec(globalPosition);
    if (chosen == justThis || chosen == whole)
        bringBackLeftOut(path, chosen == whole);
    else if (chosen == open)
        openOnDisk(this, &m_state, absolute);
    else if (chosen == reveal)
        m_platform.revealInFileManager(absolute);
}

void ChangesView::bringBackLeftOut(const QString &path, bool wholeRule)
{
    const auto rule = m_leftOutRules.constFind(path);
    if (rule == m_leftOutRules.constEnd())
        return;
    core::GitOperation *operation = wholeRule ? m_backend.removeLeaveOutRule(rule->listPath, rule->line, rule->pattern)
                                              : m_backend.stopLeavingOutPath(path, rule->path.endsWith(QLatin1Char('/')));
    setActionRunning(true);
    onFinished(this, operation, [this] { setActionRunning(false); }, [this](const core::UserFacingError &error) {
        setActionRunning(false);
        if (error.isError())
            ErrorDialog::showError(error, this);
    });
}

void ChangesView::addLeaveOutMenu(QMenu &menu, const QString &path, bool isFolder, bool saved)
{
    const bool idle = m_runningActions == 0;
    QMenu *leaveOut = menu.addMenu(themeIcon(QStringLiteral("filter")), core::L(QStringLiteral("changes.leaveOut")));
    leaveOut->setToolTipsVisible(true);
    leaveOut->setEnabled(idle);
    const QList<core::IgnoreChoice> choices = core::IgnoreList::choicesFor(path, isFolder);
    for (const core::IgnoreChoice &choice : choices) {
        QString key;
        switch (choice.scope) {
        case core::IgnoreScope::File: key = QStringLiteral("changes.leaveOutFile"); break;
        case core::IgnoreScope::Type: key = QStringLiteral("changes.leaveOutType"); break;
        case core::IgnoreScope::Folder:
        case core::IgnoreScope::TopFolder: key = QStringLiteral("changes.leaveOutFolder"); break;
        }
        const QVariantMap name{{QStringLiteral("name"), choice.label}};
        QAction *action = leaveOut->addAction(core::L(key, name));
        action->setToolTip(core::L(QStringLiteral("changes.leaveOutLine"), {{QStringLiteral("line"), choice.line}}));
        connect(action, &QAction::triggered, this, [this, choice] { confirmLeaveOut(choice, false); });
    }
    if (!saved || choices.isEmpty())
        return;
    QAction *stopKeeping = menu.addAction(core::L(QStringLiteral("changes.stopKeepingFileMore")));
    stopKeeping->setToolTip(core::L(QStringLiteral("changes.stopKeepingFileHint")));
    stopKeeping->setEnabled(idle);
    const core::IgnoreChoice file = choices.constFirst();
    connect(stopKeeping, &QAction::triggered, this, [this, file] { confirmLeaveOut(file, true); });
}

void ChangesView::confirmLeaveOut(const core::IgnoreChoice &choice, bool stopKeeping)
{
    auto preview = std::make_shared<core::IgnorePreview>();
    whenSucceeded(this, m_backend.previewIgnore(choice.line, [preview](const core::IgnorePreview &found) { *preview = found; }),
                  [this, choice, stopKeeping, preview] {
        QString titleKey;
        switch (choice.scope) {
        case core::IgnoreScope::File: titleKey = QStringLiteral("leaveOut.titleFile"); break;
        case core::IgnoreScope::Type: titleKey = QStringLiteral("leaveOut.titleType"); break;
        case core::IgnoreScope::Folder:
        case core::IgnoreScope::TopFolder: titleKey = QStringLiteral("leaveOut.titleFolder"); break;
        }
        const QVariantMap name{{QStringLiteral("name"), choice.label}};
        QStringList details{core::L(QStringLiteral("leaveOut.whatHappens"), {{QStringLiteral("line"), choice.line}})};
        if (preview->newFiles > 0)
            details.append(core::Ln(QStringLiteral("leaveOut.newFiles"), preview->newFiles));
        const int savedCount = static_cast<int>(preview->saved.size());
        if (savedCount > 0)
            details.append(core::Ln(QStringLiteral("leaveOut.savedFiles"), savedCount));

        QMessageBox box(QMessageBox::Question, core::L(QStringLiteral("leaveOut.windowTitle")),
                        core::L(titleKey, name), QMessageBox::NoButton, this);
        box.setInformativeText(details.join(QStringLiteral("\n\n")));
        if (savedCount > 0) {
            auto *forget = new QCheckBox(core::Ln(QStringLiteral("leaveOut.stopKeeping"), savedCount), &box);
            forget->setToolTip(core::L(QStringLiteral("leaveOut.stopKeepingHint")));
            forget->setChecked(stopKeeping);
            box.setCheckBox(forget);
            box.setDetailedText(preview->saved.join(QLatin1Char('\n')));
        }
        QPushButton *confirm = box.addButton(core::L(QStringLiteral("leaveOut.confirm")), QMessageBox::AcceptRole);
        QPushButton *cancel = box.addButton(core::L(QStringLiteral("leaveOut.cancel")), QMessageBox::RejectRole);
        box.setDefaultButton(confirm);
        box.setEscapeButton(cancel);
        box.exec();
        if (box.clickedButton() != confirm)
            return;

        const bool forgetSaved = box.checkBox() && box.checkBox()->isChecked();
        setActionRunning(true);
        onFinished(this, m_backend.ignorePath(choice.line, forgetSaved), [this] { setActionRunning(false); },
                   [this](const core::UserFacingError &error) {
                       setActionRunning(false);
                       if (error.isError())
                           ErrorDialog::showError(error, this);
                   });
    });
}

void ChangesView::setChecked(const QList<core::FileChange> &files, bool checked)
{
    for (const core::FileChange &file : files) {
        const QModelIndex index = m_model.indexForPath(file.path);
        if (index.isValid())
            m_model.setData(index, checked ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
    }
}

QList<core::FileChange> ChangesView::selectedFiles() const
{
    // Selecting a folder means every file inside it; don't count a file twice.
    QList<core::FileChange> files;
    QSet<QString> seen;
    const QModelIndexList rows = m_files->selectionModel()->selectedRows();
    for (const QModelIndex &index : rows) {
        for (const core::FileChange &file : m_model.filesUnder(index)) {
            if (!seen.contains(file.path)) {
                seen.insert(file.path);
                files.append(file);
            }
        }
    }
    return files;
}

void ChangesView::setActionRunning(bool running)
{
    m_runningActions = std::max(0, m_runningActions + (running ? 1 : -1));
    const bool idle = m_runningActions == 0;
    m_selectAll->setEnabled(idle && !m_model.files().isEmpty());
    m_renameBanner->setEnabled(idle);
    m_composer->setEnabled(idle);
    m_files->setEnabled(idle); // ticks must not change while a snapshot or discard runs
    m_reserveButton->setEnabled(idle);
}

} // namespace gitease::ui
