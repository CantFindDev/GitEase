#include "ui/shell/Shortcuts.h"
#include "core/model/SnapshotTags.h"
#include "core/notes/Notes.h"
#include "ui/views/TimelineView.h"
#include "ui/components/FlowLayout.h"
#include "core/i18n/Localization.h"
#include "app/settings/AppSettings.h"

#include "core/fs/PathUtils.h"
#include "core/history/TimelineLayout.h"
#include "core/history/VersionCards.h"
#include "core/model/FileTreeModel.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "core/model/VersionNames.h"
#include "ui/dialogs/BringBackDialog.h"
#include "ui/KeptWorkText.h"
#include "ui/OperationFeedback.h"
#include "ui/dialogs/BringInDialog.h"
#include "ui/dialogs/FixWordingDialog.h"
#include "ui/dialogs/RewindVersion.h"
#include "ui/dialogs/VersionNameDialog.h"
#include "ui/views/PutAsideView.h"
#include "ui/models/TimelineModel.h"
#include "ui/components/FileMenu.h"
#include "ui/components/Buttons.h"
#include "ui/components/FileRefCompleter.h"
#include "ui/components/FileListControls.h"
#include "ui/components/Skeleton.h"
#include "ui/components/ZoomControls.h"
#include "ui/components/FloatingPanel.h"
#include "ui/components/Inputs.h"
#include "ui/components/Labels.h"
#include "ui/components/Paint.h"
#include "ui/components/RegionSplit.h"
#include "ui/widgets/TagPicker.h"
#include "ui/widgets/TagStrip.h"
#include "ui/widgets/GraphView.h"
#include "ui/widgets/DiffView.h"
#include "ui/shell/StudioSelection.h"
#include "ui/components/MentionCompleter.h"
#include "ui/widgets/FileTableHeader.h"
#include "ui/widgets/FileTreeDelegate.h"
#include "ui/widgets/TimelineDelegate.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/tutorial/TourAnchor.h"

#include <QCheckBox>
#include <QComboBox>
#include <QPainter>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QKeyEvent>
#include <QApplication>
#include <QListView>
#include <QLocale>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QTreeView>
#include <QVBoxLayout>

#include <algorithm>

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

// The least height the floating details need before they scroll: title, actions, a few files and
// a preview. A window size, like a dialog's minimum, not a design token.
constexpr int kInspectorMinHeight = 560;

QString colored(const QString &text, int colorIndex)
{
    return QStringLiteral("<span style=\"color:%1\">%2</span>")
        .arg(TimelineDelegate::laneColor(colorIndex).name(), text.toHtmlEscaped());
}

} // namespace

TimelineView::TimelineView(core::IGitBackend &backend, const platform::IPlatform &platform, Mode mode,
                           app::AppSettings &settings, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
    , m_backend(backend)
    , m_platform(platform)
    , m_state(*backend.state())
    , m_mode(mode)
    , m_model(new TimelineModel(this))
    , m_files(new core::FileTreeModel(/*checkable=*/false, this))
    , m_heading(new QLabel(this))
    , m_stack(new QStackedWidget(this))
    , m_list(new QListView(m_stack))
    , m_emptyState(new QLabel(m_stack))
    , m_snapshotTitle(new QLabel(this))
    , m_kindIcon(new QLabel(this))
    , m_avatar(new Avatar(QString(), QString(), QStringLiteral("sm"), this))
    , m_meta(new QLabel(this))
    , m_notUploaded(new Chip(core::L(QStringLiteral("rail.notUploaded")), ChipStyle::Neutral, this))
    , m_notGotYet(new Chip(core::L(QStringLiteral("rail.notGotYetChip")), ChipStyle::Neutral, this))
    , m_shortId(new QLabel(this))
    , m_descriptionCard(new QWidget(this))
    , m_description(new QLabel(m_descriptionCard))
    , m_facts(new QLabel(this))
    , m_fileSearch(new SearchField(core::L(QStringLiteral("history.filterFiles")), this))
    , m_actions(new QWidget(this))
    , m_actionsLayout(new FlowLayout(m_actions, themeSpace(QStringLiteral("sm"))))
    , m_hereLine(new QWidget(this))
    , m_filesLabel(new QLabel(this))
    , m_fileTree(new QTreeView(this))
    , m_restore(new PillButton(core::L(QStringLiteral("history.restoreFileHowHereMore")), PillButton::Variant::Secondary, this))
    , m_preview(new DiffView(&settings, this))
{
    m_preview->setNotesSource(&m_state);
    m_preview->setNotesScope([this](const QString &path) {
        return m_showingKept || m_showingIncoming ? QList<core::Note>() : m_state.notesAboutOn(path, m_snapshot.id);
    });
    // ---- Left: what this list is + the snapshots ----
    m_heading->setTextFormat(Qt::RichText);
    m_heading->setWordWrap(true);

    m_list->setModel(m_model);
    m_list->setItemDelegate(new TimelineDelegate(m_list));
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    connect(m_list->selectionModel(), &QItemSelectionModel::currentChanged, this, &TimelineView::showSnapshot);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_list, &QListView::customContextMenuRequested, this, &TimelineView::showTimelineMenu);

    m_emptyState->setAlignment(Qt::AlignCenter);
    m_emptyState->setWordWrap(true);
    m_emptyState->setForegroundRole(QPalette::PlaceholderText);
    if (m_mode == Mode::AllVersions) {
        // Every version at once reads better as a canvas than as a list: the columns are the
        // versions, and the lines between them are where work started and where it came back.
        m_graph = new GraphView(m_stack);
        markTourAnchor(m_graph, QStringLiteral("allVersions.canvas"));
        connect(m_graph, &GraphView::snapshotChosen, this, [this](const core::Snapshot &snapshot) {
            selectRow(m_model->rowForSnapshot(snapshot.id));
        });
        connect(m_graph, &GraphView::keptWorkChosen, this, [this](const core::PutAsideEntry &entry) {
            selectRow(m_model->rowForKept(entry.ref));
        });
        m_graph->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(m_graph, &QWidget::customContextMenuRequested, this, &TimelineView::showTimelineMenu);
        m_stack->addWidget(m_graph);
    }
    m_stack->addWidget(m_list);
    m_stack->addWidget(m_emptyState);

    auto *left = new QWidget(this);
    m_left = left;
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    if (m_mode == Mode::CurrentVersion)
        leftLayout->addWidget(m_heading);
    if (m_mode == Mode::CurrentVersion) {
        // Scrolling a hundred snapshots to find "the one about the cover" is the thing people
        // give up on (docs/07).
        m_search = new QLineEdit(left);
        m_search->setPlaceholderText(core::L(QStringLiteral("history.searchPlaceholder")));
        m_search->setToolTip(core::L(QStringLiteral("history.searchHint")));
        m_search->setAccessibleName(core::L(QStringLiteral("history.searchPlaceholder")));
        m_search->setClearButtonEnabled(true);
        m_search->addAction(themeIcon(QStringLiteral("search")), QLineEdit::LeadingPosition);
        connect(m_search, &QLineEdit::textChanged, this, [this](const QString &text) {
            const QString chosen = m_model->rowAt(m_list->currentIndex().row())
                                       ? m_model->rowAt(m_list->currentIndex().row())->snapshot.id
                                       : QString();
            m_model->setFilter(text);
            updateEmptyState();
            // Keep the same snapshot selected when it survives the search.
            const int row = chosen.isEmpty() ? -1 : m_model->rowForSnapshot(chosen);
            if (row >= 0)
                selectRow(row);
            else if (m_model->rowCount() > 0)
                selectRow(0);
        });
        leftLayout->addWidget(m_search);
    }
    if (m_mode == Mode::CurrentVersion)
        leftLayout->addWidget(m_stack, 1);
    else
        left->hide(); // "All versions" puts the heading and the canvas straight into the page

    // ---- Right: the selected snapshot, what you can do with it, its files and a preview ----
    QFont titleFont = themeFont(QStringLiteral("title"));
    titleFont.setBold(true);
    m_snapshotTitle->setFont(titleFont);
    m_snapshotTitle->setWordWrap(true);
    m_snapshotTitle->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_snapshotTitle->setMaximumHeight(QFontMetrics(titleFont).lineSpacing() * 2 + 2);
    const int glyph = Theme::instance().size(QStringLiteral("icon.md"), 20);
    m_kindIcon->setPixmap(themeIconPixmap(QStringLiteral("put-aside"), glyph, QStringLiteral("color.keptWork")));
    m_kindIcon->hide();
    const QFont small = themeFont(QStringLiteral("sm"));
    m_meta->setFont(small);
    m_meta->setForegroundRole(QPalette::PlaceholderText);
    m_meta->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_notUploaded->hide();
    m_notUploaded->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_notGotYet->hide();
    m_notGotYet->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_meta->setWordWrap(true);
    m_shortId->setFont(themeMonoFont(QStringLiteral("sm")));
    m_shortId->setForegroundRole(QPalette::PlaceholderText);
    m_shortId->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_description->setWordWrap(true);
    m_description->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_descriptionCard->setObjectName(QStringLiteral("descriptionCard"));
    m_descriptionCard->setAttribute(Qt::WA_StyledBackground);
    m_descriptionCard->setStyleSheet(QStringLiteral("#descriptionCard { background: %1; border-radius: %2px; }")
                                         .arg(themeColor(QStringLiteral("color.bg.raised")).name())
                                         .arg(themeRadius(QStringLiteral("md"))));
    auto *descriptionLayout = new QVBoxLayout(m_descriptionCard);
    const int cardPad = themeSpace(QStringLiteral("md"));
    descriptionLayout->setContentsMargins(cardPad, themeSpace(QStringLiteral("sm")), cardPad, themeSpace(QStringLiteral("sm")));
    descriptionLayout->addWidget(m_description);
    m_descriptionCard->hide();
    m_facts->setFont(small);
    m_facts->setForegroundRole(QPalette::PlaceholderText);
    m_facts->setWordWrap(true);
    m_facts->hide();
    connect(&m_state, &core::RepositoryState::fileNotesChanged, this, &TimelineView::updateNotesByFile);
    connect(&m_state, &core::RepositoryState::fileNotesChanged, this, [this] {
        m_model->setCorrections(m_state.corrections());
        if (!m_showingKept && !m_snapshot.id.isEmpty()) {
            const QString corrected = m_state.correctionFor(m_snapshot.id);
            const QString own = core::SnapshotTags::shownTitle(m_snapshot.subject);
            m_snapshotTitle->setText(corrected.isEmpty() ? own : corrected);
            m_originalTitle->setText(own);
            m_originalTitle->setVisible(!corrected.isEmpty());
        }
    });

    connect(m_fileSearch, &SearchField::searchChanged, this, [this](const QString &text) {
        m_files->setFilter(text);
        m_fileSearch->setMatchCount(text.isEmpty() ? -1 : m_files->visibleFileCount());
        m_fileTree->expandAll();
    });
    m_actionsLayout->setContentsMargins(0, themeSpace(QStringLiteral("xs")), 0,
                                        themeSpace(QStringLiteral("xs")));
    {
        auto *hereLayout = new QHBoxLayout(m_hereLine);
        hereLayout->setContentsMargins(0, themeSpace(QStringLiteral("xs")), 0, 0);
        auto *hereIcon = new QLabel(m_hereLine);
        hereIcon->setPixmap(themeIconPixmap(QStringLiteral("check"), fontMetrics().height(), QStringLiteral("color.state.added")));
        auto *here = new QLabel(core::L(QStringLiteral("history.projectFolderSnapshotRightNow")), m_hereLine);
        QFont font = here->font();
        font.setBold(true);
        here->setFont(font);
        here->setWordWrap(true);
        hereLayout->addWidget(hereIcon, 0, Qt::AlignTop);
        hereLayout->addWidget(here, 1);
        m_hereLine->hide();
    }

    m_filesLabel->setFont(small);
    m_filesLabel->setForegroundRole(QPalette::PlaceholderText);

    m_fileTree->setModel(m_files);
    m_preview->setProjectFolder([this] { return m_backend.state() ? m_backend.state()->root() : QString(); }, &platform);
    m_preview->setPictureSource(&m_backend);
    m_preview->setFmodLoader([this](const QString &folder, std::function<void(const core::FmodFiles &)> done) {
        onFinished(this, m_showingKept ? m_backend.loadPutAsideFmodChanges(folder, m_kept, std::move(done))
                                       : m_backend.loadFmodChanges(folder, m_snapshot, std::move(done)), {}, {});
    });
    connect(m_preview, &DiffView::closeRequested, this, [this] {
        m_fileTree->selectionModel()->clear();
        m_selectedFilePath.clear();
        updateRestoreButton();
    });
    auto *fileDelegate = new FileTreeDelegate(m_fileTree);
    m_fileTree->setItemDelegate(fileDelegate);
    if (core::RepositoryState *state = m_backend.state()) {
        fileDelegate->setRepositoryRoot(state->root());
        connect(state, &core::RepositoryState::opened, fileDelegate, [fileDelegate, state] { fileDelegate->setRepositoryRoot(state->root()); });
    }
    m_fileTree->setHeaderHidden(true);
    m_fileTree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_fileTree->setUniformRowHeights(true);
    m_fileTree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_fileTree->selectionModel(), &QItemSelectionModel::currentChanged, this, &TimelineView::showFilePreview);
    connect(m_fileTree, &QTreeView::customContextMenuRequested, this, &TimelineView::showFileContextMenu);
    connect(m_files, &QAbstractItemModel::modelReset, m_fileTree, &QTreeView::expandAll);
    connect(m_files, &core::FileTreeModel::checkedCountChanged, this, [this] {
        if (m_showingKept)
            rebuildActionButtons(m_list->currentIndex().row());
    });

    m_restore->setIconName(QStringLiteral("restore"));
    m_restore->setToolTip(core::L(QStringLiteral("history.makeSelectedFileLookExactlyLike")));
    m_restore->setEnabled(false);
    connect(m_restore, &QPushButton::clicked, this, [this] {
        if (const core::FileChange *file = m_files->fileAt(m_fileTree->currentIndex()))
            confirmAndRestore({*file});
    });
    m_restoreBar = new QWidget(this);
    auto *restoreRow = new QHBoxLayout(m_restoreBar);
    restoreRow->setContentsMargins(0, themeSpace(QStringLiteral("sm")), 0, 0);
    restoreRow->addWidget(m_restore);
    restoreRow->addStretch();
    m_preview->setDetailsExtra(m_restoreBar);

    m_noteBox = new QWidget(this);
    m_noteText = new QLineEdit(m_noteBox);
    m_noteText->setPlaceholderText(core::L(QStringLiteral("notes.placeholder")));
    m_noteText->setAccessibleName(core::L(QStringLiteral("notes.boxName")));
    m_noteText->setClearButtonEnabled(true);
    m_noteMentions = new MentionCompleter(m_noteText);
    m_noteRefs = new FileRefCompleter(m_noteText);
    m_filesSkeleton = new Skeleton(Skeleton::Shape::FileRows, this, m_fileTree);
    m_noteAboutFile = new Switch(m_noteBox);
    m_noteAboutFile->setToolTip(core::L(QStringLiteral("notes.aboutFileHint")));
    m_notePost = new QPushButton(core::L(QStringLiteral("notes.post")), m_noteBox);
    m_notePost->setIcon(themeIcon(QStringLiteral("edit-file")));
    m_notePost->setEnabled(false);
    connect(m_noteText, &QLineEdit::textChanged, this, [this](const QString &text) { m_notePost->setEnabled(!text.trimmed().isEmpty()); });
    connect(m_noteText, &QLineEdit::returnPressed, this, &TimelineView::postNote);
    connect(m_notePost, &QPushButton::clicked, this, &TimelineView::postNote);
    auto *noteLayout = new QHBoxLayout(m_noteBox);
    noteLayout->setContentsMargins(0, themeSpace(QStringLiteral("xs")), 0, themeSpace(QStringLiteral("xs")));
    noteLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    noteLayout->addWidget(m_noteText, 1);
    noteLayout->addWidget(m_noteAboutFile);
    noteLayout->addWidget(m_notePost);
    auto *closeNote = new IconButton(QStringLiteral("close"), core::L(QStringLiteral("composer.closeNote")), m_noteBox);
    noteLayout->addWidget(closeNote, 0, Qt::AlignVCenter);
    connect(closeNote, &QToolButton::clicked, this, &TimelineView::closeNoteBox);
    m_noteText->installEventFilter(this);
    m_noteBox->setVisible(false);
    markTourAnchor(m_noteBox, QStringLiteral("history.noteBox"));
    markTourAnchor(m_noteText, QStringLiteral("history.noteText"));
    markTourAnchor(m_notePost, QStringLiteral("history.notePost"));
    m_leaveNoteRow = new QWidget(this);
    markTourAnchor(m_leaveNoteRow, QStringLiteral("history.leaveNote"));
    m_leaveNote = new PillButton(core::L(QStringLiteral("composer.leaveNote")), PillButton::Variant::Secondary, m_leaveNoteRow);
    m_leaveNote->setIconName(QStringLiteral("edit-file"));
    m_leaveNote->setInkToken(QStringLiteral("color.state.note"));
    m_leaveNote->setToolTip(core::L(QStringLiteral("composer.leaveNoteRow")));
    connect(m_leaveNote, &QPushButton::clicked, this, &TimelineView::openNoteBox);
    auto *leaveNoteLayout = new QHBoxLayout(m_leaveNoteRow);
    leaveNoteLayout->setContentsMargins(0, 0, 0, 0);
    leaveNoteLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    leaveNoteLayout->addWidget(m_leaveNote, 0, Qt::AlignVCenter);
    // The snapshot's notes are read in Notes, on their own, not listed here (owner 2026-10-08).
    m_viewNotes = new PillButton(QString(), PillButton::Variant::Secondary, m_leaveNoteRow);
    m_viewNotes->setIconName(QStringLiteral("note"));
    m_viewNotes->setInkToken(QStringLiteral("color.state.note"));
    m_viewNotes->setToolTip(core::L(QStringLiteral("history.viewNotesHint")));
    m_viewNotes->hide();
    connect(m_viewNotes, &QPushButton::clicked, this, [this] { emit notesRequested(m_snapshot.id); });
    leaveNoteLayout->addWidget(m_viewNotes, 0, Qt::AlignVCenter);
    leaveNoteLayout->addStretch(1);
    m_leaveNoteRow->setVisible(false);

    auto *details = new QWidget(this);
    auto *detailsLayout = new QVBoxLayout(details);
    detailsLayout->setContentsMargins(0, 0, 0, 0);
    detailsLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    auto *titleRow = new QHBoxLayout;
    titleRow->setSpacing(themeSpace(QStringLiteral("sm")));
    titleRow->addWidget(m_kindIcon, 0, Qt::AlignTop);
    titleRow->addWidget(m_snapshotTitle, 1);
    m_originalTitle = new QLabel(this);
    QFont struck = themeFont(QStringLiteral("sm"));
    struck.setStrikeOut(true);
    m_originalTitle->setFont(struck);
    m_originalTitle->setForegroundRole(QPalette::PlaceholderText);
    m_originalTitle->setToolTip(core::L(QStringLiteral("history.originalTitleHint")));
    m_originalTitle->setWordWrap(true);
    m_originalTitle->hide();
    auto *metaRow = new QHBoxLayout;
    metaRow->setSpacing(themeSpace(QStringLiteral("xs")));
    metaRow->addWidget(m_avatar);
    metaRow->addWidget(m_meta, 1);
    metaRow->addWidget(m_notUploaded);
    metaRow->addWidget(m_notGotYet);
    metaRow->addWidget(m_shortId);
    auto *filesRow = new QHBoxLayout;
    filesRow->setSpacing(themeSpace(QStringLiteral("sm")));
    filesRow->addWidget(m_fileSearch, 2);
    filesRow->addWidget(m_filesLabel);
    filesRow->addStretch(1);
    detailsLayout->addLayout(titleRow);
    detailsLayout->addWidget(m_originalTitle);
    detailsLayout->addLayout(metaRow);
    m_tagStrip = new TagStrip(this);
    detailsLayout->addWidget(m_tagStrip);
    connect(m_tagStrip, &TagStrip::pickRequested, this, [this](const QRect &where) {
        const core::Snapshot snapshot = shownSnapshot();
        if (snapshot.id.isEmpty())
            return;
        pickSnapshotTags(m_tagStrip, where, m_backend, m_state, snapshot);
    });
    const auto showTags = [this] {
        const core::Snapshot snapshot = shownSnapshot();
        QList<core::TagDefinition> tags;
        for (const QString &id : m_state.tagsOn(snapshot.id)) {
            for (const core::TagDefinition &tag : m_state.tagDefinitions()) {
                if (tag.id == id)
                    tags.append(tag);
            }
        }
        m_tagStrip->setTags(tags);
        m_tagStrip->setVisible(!snapshot.id.isEmpty() && !core::isNoteSnapshot(snapshot));
    };
    connect(&m_state, &core::RepositoryState::tagsChanged, this, showTags);
    connect(&m_state, &core::RepositoryState::tagListsChanged, this, showTags);
    connect(&m_state, &core::RepositoryState::tagListsChanged, m_list->viewport(), QOverload<>::of(&QWidget::update));
    if (m_graph) {
        const auto graphTags = [this] { m_graph->setTags(m_state.tagSets(), m_state.tagDefinitions()); };
        connect(&m_state, &core::RepositoryState::tagsChanged, m_graph, graphTags);
        connect(&m_state, &core::RepositoryState::tagListsChanged, m_graph, graphTags);
        // A convention's colour is no tag's business, so the tags above may read the same.
        connect(&m_state, &core::RepositoryState::tagListsChanged, m_graph, &GraphView::conventionsChanged);
    }
    m_showTags = showTags;
    detailsLayout->addWidget(m_descriptionCard);
    detailsLayout->addWidget(m_hereLine);
    detailsLayout->addWidget(m_actions);
    detailsLayout->addWidget(m_facts);
    detailsLayout->addWidget(m_leaveNoteRow);
    detailsLayout->addWidget(m_noteBox);
    detailsLayout->addLayout(filesRow);
    QWidget *fileTable = FileTableHeader::withHeader(m_fileTree, *m_files, this);
    detailsLayout->addWidget(fileTable, 1);
    m_fileArrange = new FileListControls(m_fileTree, fileTable, *m_files, m_settings, this);
    m_filesSkeleton->alsoOver(m_fileArrange->grid());
    m_fileArrange->addTo(filesRow);
    detailsLayout->addWidget(m_fileArrange->grid(), 1);
    m_fileArrange->setListShown(true);
    if (core::RepositoryState *state = m_backend.state()) {
        m_fileArrange->setRepositoryRoot(state->root());
        connect(state, &core::RepositoryState::opened, m_fileArrange, [this, state] { m_fileArrange->setRepositoryRoot(state->root()); });
    }
    connect(m_fileArrange, &FileListControls::arrangementChanged, m_fileTree, &QTreeView::expandAll);
    connect(m_fileArrange, &FileListControls::contextMenuRequested, this, &TimelineView::showFileContextMenuIn);
    m_detailsSkeleton = Skeleton::covering(Skeleton::Shape::Details, details);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, themeSpace(QStringLiteral("sm")), 0, 0);
    QWidget *right = nullptr;
    if (m_mode == Mode::AllVersions) {
        auto *stacked = new QSplitter(Qt::Vertical, this);
        stacked->addWidget(details);
        stacked->addWidget(m_preview);
        stacked->setStretchFactor(0, 2);
        stacked->setStretchFactor(1, 3);
        stacked->setChildrenCollapsible(false);
        right = stacked;
    } else {
        auto *regions = new RegionSplit(QStringLiteral("history"), details, m_preview, core::L(QStringLiteral("layout.viewerName")),
                                        m_settings, this);
        regions->watchList(m_fileTree);
        regions->watchList(m_fileArrange->grid());
        connect(m_preview, &DiffView::closeRequested, regions, &RegionSplit::dismiss);
        right = regions;
    }

    if (m_mode == Mode::AllVersions) {
        // The whole panel is the canvas, like a node-graph editor; a card's details float over it
        // when the card is clicked and go away when empty canvas is clicked (docs/ui/05 §5).
        auto *toolbar = new QHBoxLayout;
        toolbar->setContentsMargins(0, 0, 0, 0);
        toolbar->addWidget(m_heading, 1);
        // One version at a time, with the rest still there but faded, to follow a single line of
        // work through the whole history.
        m_versionFocus = new QComboBox(this);
        m_versionFocus->setToolTip(core::L(QStringLiteral("graph.showVersionHint")));
        m_versionFocus->setAccessibleName(core::L(QStringLiteral("graph.showVersionHint")));
        m_versionFocus->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        m_versionFocus->addItem(core::L(QStringLiteral("graph.showEveryVersion")));
        connect(m_versionFocus, &QComboBox::activated, this, [this](int index) {
            m_graph->setFocusVersion(index <= 0 ? QString() : m_versionFocus->itemData(index).toString());
        });
        toolbar->addWidget(m_versionFocus, 0, Qt::AlignTop);
        auto *zoom = new ZoomControls(QStringLiteral("graphZoomIn"), QStringLiteral("graphZoomOut"), QStringLiteral("graphFit"), this);
        connect(zoom, &ZoomControls::zoomInRequested, this, [this] { m_graph->zoomBy(1.25); });
        connect(zoom, &ZoomControls::zoomOutRequested, this, [this] { m_graph->zoomBy(1 / 1.25); });
        connect(zoom, &ZoomControls::fitRequested, this, [this] { m_graph->fitGraph(); });
        connect(zoom, &ZoomControls::zoomToRequested, this, [this](qreal level) { m_graph->zoomBy(level / std::max(m_graph->zoom(), 0.0001)); });
        connect(m_graph, &GraphView::zoomChanged, zoom, [zoom](qreal level) { zoom->setZoom(level, false); });
        zoom->setZoom(m_graph->zoom(), false);
        toolbar->addWidget(zoom, 0, Qt::AlignTop);
        m_heading->setToolTip(core::L(QStringLiteral("graph.clickHint")));

        auto *canvas = new QWidget(this);
        auto *canvasLayout = new QVBoxLayout(canvas);
        canvasLayout->setContentsMargins(0, 0, 0, 0);
        canvasLayout->addWidget(m_stack);
        m_inspector = new FloatingPanel(core::L(QStringLiteral("graph.detailsName")), canvas);
        // In a short window the panel scrolls instead of squeezing the title into the file list.
        auto *scroll = new QScrollArea(m_inspector);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        right->setMinimumHeight(kInspectorMinHeight);
        scroll->setWidget(right);
        // The panel paints its own raised surface; the scroll area must not cover it.
        right->setAutoFillBackground(false);
        scroll->viewport()->setAutoFillBackground(false);
        m_inspector->contentLayout()->addWidget(scroll);
        m_inspector->setPreferredWidth(m_settings.detailsPanelWidth());
        connect(m_inspector, &FloatingPanel::widthChosen, this, [this](int width) { m_settings.setDetailsPanelWidth(width); });

        connect(m_inspector, &FloatingPanel::coverChanged, this, [this] {
            const QRect covered = m_inspector->coveredRect();
            m_graph->setCoveredRect(covered.isEmpty() ? QRect()
                                                      : QRect(m_graph->mapFrom(m_inspector->parentWidget(), covered.topLeft()),
                                                              covered.size()));
        });
        const auto open = [this] { m_inspector->showPanel(); };
        connect(m_graph, &GraphView::snapshotChosen, this, open);
        connect(m_graph, &GraphView::keptWorkChosen, this, open);
        connect(m_graph, &GraphView::emptySpaceClicked, m_inspector, &FloatingPanel::hidePanel);
        // Esc closes the details wherever focus is on the canvas, not only inside the panel.
        auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), canvas);
        escape->setContext(Qt::WidgetWithChildrenShortcut);
        connect(escape, &QShortcut::activated, m_inspector, &FloatingPanel::hidePanel);
        connect(m_inspector, &FloatingPanel::closed, m_graph, [this] { m_graph->setFocus(Qt::OtherFocusReason); });

        layout->addLayout(toolbar);
        layout->addWidget(canvas, 1);
    } else {
        auto *splitter = new QSplitter(Qt::Horizontal, this);
        // The timeline is the point of this screen: in a narrow panel the detail side gives way
        // first, rather than the list being squeezed into a column of single words.
        left->setMinimumWidth(260);
        splitter->addWidget(left);
        splitter->addWidget(right);
        splitter->setStretchFactor(0, 1);
        splitter->setStretchFactor(1, 1);
        splitter->setChildrenCollapsible(false);
        layout->addWidget(splitter);
    }

    connect(&m_state, &core::RepositoryState::opened, this, &TimelineView::onOpened);
    connect(&m_state, &core::RepositoryState::statusChanged, this, &TimelineView::onStatusChanged);
    connect(&m_state, &core::RepositoryState::putAsideChanged, this, [this] {
        m_needsReload = true; // red rows for kept work
        reloadIfNeeded();
    });
    onOpened();
}

void TimelineView::setAdvancedMode(bool)
{
    // The details and the buttons are both built from the current row, so redrawing it is what
    // applies the change.
    showSnapshot(m_list->currentIndex());
}

void TimelineView::setListVisible(bool visible)
{
    if (m_left && m_mode == Mode::CurrentVersion)
        m_left->setVisible(visible);
}

void TimelineView::showSnapshotById(const QString &snapshotId)
{
    m_showingIncoming = false;
    m_wantedKeptRef.clear();
    const int row = m_model->rowForSnapshot(snapshotId);
    if (row >= 0) {
        selectRow(row);
        return;
    }
    // Not loaded yet: reload() keeps this choice when the timeline arrives.
    m_showingKept = false;
    m_snapshot = {};
    m_snapshot.id = snapshotId;
    if (m_snapshotTitle->text().isEmpty())
        m_detailsSkeleton->start(core::L(QStringLiteral("history.loadingSnapshot")));
}

void TimelineView::showIncoming(const core::Snapshot &snapshot)
{
    m_wantedKeptRef.clear();
    const bool sameSnapshot = m_showingIncoming && snapshot.id == m_snapshot.id;
    m_showingIncoming = true;
    m_showingKept = false;
    m_snapshot = snapshot;
    {
        const QSignalBlocker blocker(m_list->selectionModel());
        m_list->selectionModel()->clearSelection();
        m_list->selectionModel()->setCurrentIndex({}, QItemSelectionModel::NoUpdate);
    }
    rebuildActionButtons(-1);
    Header header;
    header.title = core::SnapshotTags::shownTitle(snapshot.subject);
    header.author = snapshot.authorName;
    header.email = snapshot.authorEmail;
    header.meta = core::L(QStringLiteral("history.metaOnline"),
                          {{QStringLiteral("person"), snapshot.authorName},
                           {QStringLiteral("when"), TimelineDelegate::fullTime(snapshot.when, QDateTime::currentDateTime())}});
    header.shortId = m_settings.advancedMode() ? snapshot.shortId() : QString();
    header.description = snapshot.description.section(QLatin1Char('\n'), 1).trimmed();
    header.facts = core::L(QStringLiteral("rail.incoming.hint"));
    header.notGotYet = true;
    showHeader(header);
    auto *sync = new PillButton(m_syncText, PillButton::Variant::Primary, m_actions);
    sync->setIconName(m_syncIcon);
    sync->setToolTip(m_syncTip);
    sync->setEnabled(m_syncEnabled);
    m_incomingSync = sync;
    connect(sync, &QPushButton::clicked, this, &TimelineView::syncRequested);
    m_actionsLayout->addWidget(sync);
    m_actions->show();
    updateRestoreButton();
    if (sameSnapshot && !m_files->files().isEmpty()) {
        updateFileCount();
        takeWantedFile(m_files->files());
        return;
    }
    m_filesLabel->clear();

    const int request = ++m_request;
    m_files->setCheckable(false);
    m_files->setFiles({});
    m_filesSkeleton->start(core::L(QStringLiteral("history.loadingFiles")));
    m_preview->showLoading();
    QPointer<TimelineView> self(this);
    const auto operation = m_backend.loadSnapshotFiles(m_snapshot, [self, request](const QList<core::FileChange> &files) {
        if (!self || request != self->m_request)
            return;
        self->m_filesSkeleton->stop();
        self->m_files->setFiles(files);
        self->updateFileCount();
        const QModelIndex first = firstFile(*self->m_files);
        if (first.isValid())
            self->m_fileTree->selectionModel()->setCurrentIndex(first, QItemSelectionModel::ClearAndSelect);
        else {
            self->m_preview->setPath({});
            self->m_preview->showMessage(core::L(QStringLiteral("history.snapshotDidntChangeAnyFiles")));
        }
    });
    onFinished(this, operation, {}, [this, request](const core::UserFacingError &error) {
        if (request == m_request)
            m_filesSkeleton->stop();
        if (error.isError() && request == m_request)
            m_preview->showFailed(error.title(), error.message(), error.code);
    });
}

void TimelineView::showKeptByRef(const QString &ref)
{
    m_showingIncoming = false;
    const int row = m_model->rowForKept(ref);
    if (row >= 0) {
        m_wantedKeptRef.clear();
        selectRow(row);
        return;
    }
    m_wantedKeptRef = ref;
}

void TimelineView::showMenuForSelection(const QPoint &globalPosition)
{
    const QModelIndex current = m_list->currentIndex();
    if (current.isValid())
        showRowMenu(current.row(), globalPosition);
}

void TimelineView::setActive(bool active)
{
    m_active = active;
    reloadIfNeeded();
}

void TimelineView::onOpened()
{
    m_needsReload = true;
    m_lastHead.clear();
    m_lastVersion.clear();
    m_lastTips.clear();
    m_snapshot = {};
    m_showingKept = false;
    m_selectedFilePath.clear();
    ++m_request;
    m_model->setTimeline({});
    m_files->setFiles({});
    showHeader({});
    m_detailsSkeleton->start(core::L(QStringLiteral("history.loadingSnapshot")));
    m_filesLabel->clear();
    rebuildActionButtons(-1);
    m_preview->showLoading();
    updateHeading();
    reloadIfNeeded();
}

void TimelineView::onStatusChanged()
{
    // A new snapshot, bringing changes in or a different version all move the current snapshot;
    // lining up and a check online move the other versions.
    const core::RepoStatus &status = m_state.status();
    if (status.headCommit != m_lastHead || status.versionName != m_lastVersion || status.versionTips != m_lastTips) {
        m_lastHead = status.headCommit;
        m_lastVersion = status.versionName;
        m_lastTips = status.versionTips;
        m_needsReload = true;
        reloadIfNeeded();
    }
}

void TimelineView::beginSwitch(const QString &version)
{
    if (!m_switchCover)
        m_switchCover = Skeleton::covering(m_mode == Mode::AllVersions ? Skeleton::Shape::Graph : Skeleton::Shape::Snapshots, m_stack);
    m_switchTarget = version;
    m_switchCover->start(core::L(QStringLiteral("project.loadingVersion"), {{QStringLiteral("version"), version}}));
}

void TimelineView::endSwitch()
{
    m_switchTarget.clear();
    if (m_switchCover)
        m_switchCover->stop();
}

void TimelineView::reloadIfNeeded()
{
    if (m_active && m_needsReload && !m_loading && m_state.isOpen() && m_state.hasStatus())
        reload();
}

void TimelineView::reload()
{
    m_needsReload = false;
    m_loading = true;
    if (m_snapshotTitle->text().isEmpty() && !m_showingIncoming)
        m_detailsSkeleton->start(core::L(QStringLiteral("history.loadingSnapshot")));
    const QString loading = m_state.status().isVisiting() ? QString() : m_state.status().versionName;
    QPointer<TimelineView> self(this);
    const bool allVersions = m_mode == Mode::AllVersions;
    const auto operation = m_backend.loadTimeline(allVersions, [self](const core::Timeline &timeline) {
        if (!self)
            return;
        const QString selected = self->m_showingKept ? self->m_kept.id : self->m_snapshot.id;
        self->m_model->setTimeline(timeline);
        if (self->m_graph) {
            self->m_graph->setTimeline(timeline);
            self->m_graph->setTags(self->m_state.tagSets(), self->m_state.tagDefinitions());
            self->updateVersionFocus();
        }
        self->updateHeading();
        if (timeline.isEmpty()) {
            self->m_emptyState->setText(core::L(QStringLiteral("history.nothingSavedYetGoChangedFiles")));
            self->m_stack->setCurrentWidget(self->m_emptyState);
            self->m_snapshot = {};
            self->m_showingKept = false;
            self->updateNoteBox();
            self->m_files->setFiles({});
            self->showHeader({});
            self->m_filesLabel->clear();
            self->rebuildActionButtons(-1);
            self->m_preview->showMessage(core::L(QStringLiteral("history.nothingShowYet")));
            return;
        }
        self->updateEmptyState();
        if (self->m_mode == Mode::AllVersions) {
            // The facts about each version ("2 snapshots aren't in main yet") come from here.
            self->m_versions.clear();
            whenSucceeded(self, self->m_backend.loadVersions([self](const QList<core::VersionInfo> &versions) {
                if (self)
                    self->m_versions = versions;
            }), [self] {
                if (self)
                    self->showSnapshot(self->m_list->currentIndex());
            });
        }
        // Keep the selection; otherwise start where the project folder is right now.
        if (self->m_showingIncoming)
            return;
        int row = self->m_wantedKeptRef.isEmpty() ? self->m_model->rowForSnapshot(selected)
                                                   : self->m_model->rowForKept(self->m_wantedKeptRef);
        self->m_wantedKeptRef.clear();
        if (row < 0)
            row = std::max(0, timeline.headRow);
        while (row + 1 < timeline.rows.size() && !timeline.rows.at(row).isKept
               && core::isNoteSnapshot(timeline.rows.at(row).snapshot))
            ++row;
        self->selectRow(row);
    });
    onFinished(this, operation,
        [this, loading] {
            m_loading = false;
            if (!m_switchTarget.isEmpty() && loading == m_switchTarget)
                endSwitch();
            reloadIfNeeded(); // something changed while loading
        },
        [this](const core::UserFacingError &error) {
            m_loading = false;
            endSwitch();
            if (m_detailsSkeleton->isLoading()) {
                m_detailsSkeleton->stop();
                m_preview->showMessage(core::L(QStringLiteral("history.clickSnapshotSeeWhatChanged")));
            }
            if (error.isError()) {
                m_emptyState->setText(QStringLiteral("%1\n%2").arg(error.title(), error.message()));
                m_stack->setCurrentWidget(m_emptyState);
            }
        });
}

void TimelineView::updateVersionFocus()
{
    if (!m_versionFocus)
        return;
    const QString chosen = m_graph->focusVersion();
    const QStringList names = m_graph->versionNames();
    m_versionFocus->blockSignals(true);
    while (m_versionFocus->count() > 1)
        m_versionFocus->removeItem(1);
    // Each name with a dot in its lane's colour, so the list matches the canvas.
    const int side = Theme::instance().size(QStringLiteral("icon.sm"), 16);
    for (const QString &name : names) {
        QPixmap dot(side * 2, side * 2);
        dot.setDevicePixelRatio(2);
        dot.fill(Qt::transparent);
        QPainter painter(&dot);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(m_graph->versionColor(name));
        painter.drawEllipse(QRectF(side * 0.25, side * 0.25, side * 0.5, side * 0.5));
        painter.end();
        m_versionFocus->addItem(QIcon(dot), name, name);
    }
    const int index = names.indexOf(chosen);
    m_versionFocus->setCurrentIndex(index < 0 ? 0 : index + 1);
    m_versionFocus->blockSignals(false);
    if (index < 0 && !chosen.isEmpty())
        m_graph->setFocusVersion({}); // that version is gone
}

void TimelineView::selectRow(int row)
{
    if (row < 0)
        return;
    const QModelIndex index = m_model->index(row);
    if (m_list->currentIndex() == index)
        showSnapshot(index); // same row number, but the row may show something else now
    else
        m_list->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
    m_list->scrollTo(index);
    if (m_graph) {
        // The list stays the model of record for the detail panel; the canvas follows it.
        const core::TimelineRow *entry = m_model->rowAt(row);
        m_graph->selectSnapshot(entry && !entry->isKept ? entry->snapshot.id : QString());
    }
}

QString TimelineView::versionFacts(int rowIndex) const
{
    // Only "All versions" shows several versions at once, so only there does it help to say how the
    // version a snapshot belongs to relates to the one being worked on.
    const core::TimelineRow *row = m_model->rowAt(rowIndex);
    if (m_mode != Mode::AllVersions || !row || row->isKept)
        return {};
    const core::Timeline &timeline = m_model->timeline();
    if (row->lane < 0 || row->lane >= timeline.lanes.size())
        return {};
    const QString version = timeline.lanes.at(row->lane).name;
    // Against the live status, not the card's own flag: the version list is loaded separately and
    // can still describe the version the user has just left.
    const core::RepoStatus &status = m_state.status();
    if (version.isEmpty() || version == status.versionName)
        return {};

    const QList<core::VersionCard> cards = core::buildVersionCards(timeline, m_versions);
    const auto card = std::find_if(cards.cbegin(), cards.cend(),
                                   [&version](const core::VersionCard &one) { return one.name == version; });
    if (card == cards.cend())
        return {};

    QStringList facts;
    facts.append(core::L(QStringLiteral("history.partVersionVersion"), {{QStringLiteral("version"), version}}));
    if (!card->exists)
        facts.append(core::L(QStringLiteral("history.versionDeletedAfterWorkBrought")));
    else if (card->notInCurrent == 1)
        facts.append(core::L(QStringLiteral("history.snapshotsIsntVersionYet"), {{QStringLiteral("version"), currentVersionName()}}));
    else if (card->notInCurrent > 1)
        facts.append(core::L(QStringLiteral("history.countSnapshotsArentVersionYet"), {{QStringLiteral("count"), card->notInCurrent}, {QStringLiteral("version"), currentVersionName()}}));
    else if (card->mergedIntoCurrent)
        facts.append(core::L(QStringLiteral("history.everythingAlreadyVersion"), {{QStringLiteral("version"), currentVersionName()}}));
    if (!card->startedFrom.isEmpty() && !card->startedAtSubject.isEmpty())
        facts.append(core::L(QStringLiteral("history.startedVersionSnapshot"), {{QStringLiteral("version"), card->startedFrom}, {QStringLiteral("snapshot"), card->startedAtSubject}}));
    return facts.join(QLatin1Char(' '));
}

QString TimelineView::currentVersionName() const
{
    const core::RepoStatus &status = m_state.status();
    return status.detached || status.versionName.isEmpty() ? core::L(QStringLiteral("history.oneYoure")) : status.versionName;
}

void TimelineView::switchTo(const QString &version)
{
    whenSucceeded(this, m_backend.switchVersion(version), [] {});
}

void TimelineView::bringIn(const QString &version)
{
    const QString current = m_state.status().versionName;
    BringInDialog dialog(m_backend, version, current, this);
    if (dialog.exec() == QDialog::Accepted)
        whenSucceeded(this, m_backend.bringInVersion(version), [] {});
}

void TimelineView::updateEmptyState()
{
    // Three cases, not two: nothing saved yet, nothing matching the search, or the timeline itself.
    if (m_model->totalCount() == 0) {
        m_emptyState->setText(core::L(QStringLiteral("history.nothingSavedYetGoChangedFiles")));
        m_stack->setCurrentWidget(m_emptyState);
        return;
    }
    if (m_model->rowCount() == 0) {
        m_emptyState->setText(core::L(QStringLiteral("history.nothingMatchesSearch"),
                                      {{QStringLiteral("text"), m_model->filter()}}));
        m_stack->setCurrentWidget(m_emptyState);
        return;
    }
    m_stack->setCurrentWidget(m_graph ? static_cast<QWidget *>(m_graph) : static_cast<QWidget *>(m_list));
}

void TimelineView::updateHeading()
{
    const core::Timeline &timeline = m_model->timeline();
    const core::RepoStatus &status = m_state.status();
    const qsizetype snapshots = std::count_if(timeline.rows.cbegin(), timeline.rows.cend(),
                                              [](const core::TimelineRow &row) { return !row.isKept; });

    if (m_mode == Mode::CurrentVersion) {
        if (timeline.isEmpty()) {
            m_heading->setText(core::L(QStringLiteral("history.bHistoryB")));
            return;
        }
        const core::TimelineLane &lane = timeline.lanes.first();
        const QString count = snapshots == 1 ? core::L(QStringLiteral("history.snapshot")) : core::L(QStringLiteral("history.snapshotSnapshots"), {{QStringLiteral("snapshot"), snapshots}});
        const QString title = status.isVisiting() ? core::L(QStringLiteral("history.snapshotsUpOneWentBack"))
                                                  : core::L(QStringLiteral("history.everythingSavedBNameB"), {{QStringLiteral("name"), colored(QStringLiteral("● ") + lane.name, lane.colorIndex)}});
        m_heading->setText(core::L(QStringLiteral("history.titleBrSpanStyleColorGray"), {{QStringLiteral("title"), title}, {QStringLiteral("count"), count}}));
        return;
    }

    // All versions: a color legend, so every lane can be matched with its version.
    QStringList legend;
    bool anyGone = false;
    for (const core::TimelineLane &lane : timeline.lanes) {
        if (lane.bottomRow < 0)
            continue;
        if (!lane.fromVersion) {
            anyGone = true;
            continue;
        }
        const QString name = lane.isCurrent ? core::L(QStringLiteral("history.nameYoureOne"), {{QStringLiteral("name"), lane.name}})
            : lane.online                     ? core::L(QStringLiteral("history.nameOnline"), {{QStringLiteral("name"), lane.name}})
                                              : lane.name;
        const QString entry = colored(QStringLiteral("● "), lane.colorIndex) + name.toHtmlEscaped();
        legend.append(lane.isCurrent ? QStringLiteral("<b>%1</b>").arg(entry) : entry);
    }
    QString text = core::L(QStringLiteral("history.bAllVersionsB"));
    if (!legend.isEmpty())
        text += QStringLiteral("&nbsp;&nbsp;") + legend.join(QStringLiteral("&nbsp;&nbsp;&nbsp;"));
    QStringList notes;
    notes.append(core::L(QStringLiteral("history.eachVersionHasOwnColorLine")));
    if (anyGone)
        notes.append(core::L(QStringLiteral("history.grayVersionsDeletedAfterBeingBrought")));
    if (std::any_of(timeline.rows.cbegin(), timeline.rows.cend(), [](const core::TimelineRow &row) { return row.isKept; }))
        notes.append(core::L(QStringLiteral("history.redWorkPutAside")));
    if (std::any_of(timeline.rows.cbegin(), timeline.rows.cend(), [](const core::TimelineRow &row) { return row.notGotYet; }))
        notes.append(core::L(QStringLiteral("history.dashedNotGotYet")));
    text += QStringLiteral("<br><span style=\"color:gray\">%1</span>").arg(notes.join(QLatin1Char(' ')).toHtmlEscaped());
    m_heading->setText(text);
}

void TimelineView::showSnapshot(const QModelIndex &index)
{
    const core::TimelineRow *row = m_model->rowAt(index.row());
    if (!row)
        return;
    m_showingIncoming = false;
    rebuildActionButtons(index.row());
    if (row->isKept) {
        const bool sameEntry = m_showingKept && row->kept.ref == m_kept.ref && row->kept.id == m_kept.id;
        m_showingKept = true;
        m_kept = row->kept;
        m_snapshot = {};
        if (m_showTags)
            m_showTags(); // the strip follows the row now shown, not the one before
        Header header;
        header.title = KeptWorkText::title(m_kept);
        header.kept = true;
        header.meta = core::L(QStringLiteral("history.metaKept"),
                              {{QStringLiteral("ago"), TimelineDelegate::friendlyTime(m_kept.when, QDateTime::currentDateTime())},
                               {QStringLiteral("reason"), KeptWorkText::reason(m_kept)}});
        header.shortId = m_settings.advancedMode() ? m_kept.id.left(7) : QString();
        showHeader(header);
        updateRestoreButton();
        if (sameEntry && !m_files->files().isEmpty()) {
            updateFileCount();
            return;
        }
        m_filesLabel->clear();
        const int request = ++m_request;
        m_files->setCheckable(m_kept.canBringBack());
        m_files->setFiles({});
        m_filesSkeleton->start(core::L(QStringLiteral("history.loadingFiles")));
        m_preview->showLoading();
        QPointer<TimelineView> self(this);
        onFinished(this, m_backend.loadPutAsideFiles(m_kept, [self, request](const QList<core::FileChange> &files) {
            if (!self || request != self->m_request)
                return;
            self->m_filesSkeleton->stop();
            self->m_files->setFiles(files);
            self->updateFileCount();
            const QModelIndex first = firstFile(*self->m_files);
            if (first.isValid())
                self->m_fileTree->selectionModel()->setCurrentIndex(first, QItemSelectionModel::ClearAndSelect);
        }), {}, [this, request](const core::UserFacingError &error) {
            if (request == m_request)
                m_filesSkeleton->stop();
            if (error.isError() && request == m_request)
                m_preview->showMessage(error.title(), error.message());
        });
        return;
    }
    const bool sameSnapshot = !m_showingKept && row->snapshot.id == m_snapshot.id;
    m_showingKept = false;
    m_snapshot = row->snapshot;
    if (m_showTags)
        m_showTags(); // the strip follows the snapshot now shown, not the one before

    const core::Timeline &timeline = m_model->timeline();
    const QString version = row->lane >= 0 && row->lane < timeline.lanes.size() ? timeline.lanes.at(row->lane).name : QString();
    Header header;
    header.title = core::SnapshotTags::shownTitle(m_snapshot.subject);
    if (const QString corrected = m_state.correctionFor(m_snapshot.id); !corrected.isEmpty()) {
        header.original = header.title;
        header.title = corrected;
    }
    header.author = m_snapshot.authorName;
    header.email = m_snapshot.authorEmail;
    header.meta = core::L(version.isEmpty() ? QStringLiteral("history.metaNoVersion") : QStringLiteral("history.meta"),
                          {{QStringLiteral("person"), m_snapshot.authorName},
                           {QStringLiteral("when"), TimelineDelegate::fullTime(m_snapshot.when, QDateTime::currentDateTime())},
                           {QStringLiteral("version"), version}});
    header.notUploaded = row->notUploaded;
    header.shortId = m_settings.advancedMode() ? m_snapshot.shortId() : QString();
    header.description = m_snapshot.description.section(QLatin1Char('\n'), 1).trimmed();
    QStringList facts;
    if (!row->cameFrom.isEmpty())
        facts << core::L(QStringLiteral("history.madeVersionVersionBroughtLater"), {{QStringLiteral("version"), row->cameFrom}});
    if (const QString more = versionFacts(index.row()); !more.isEmpty())
        facts << more;
    header.facts = facts.join(QLatin1Char('\n'));
    showHeader(header);
    updateRestoreButton();
    if (sameSnapshot && !m_files->files().isEmpty()) {
        updateFileCount();
        return;
    }
    m_filesLabel->clear();

    const int request = ++m_request;
    m_files->setCheckable(false);
    m_files->setFiles({});
    m_filesSkeleton->start(core::L(QStringLiteral("history.loadingFiles")));
    m_preview->showLoading();
    QPointer<TimelineView> self(this);
    const auto operation = m_backend.loadSnapshotFiles(m_snapshot, [self, request](const QList<core::FileChange> &files) {
        if (!self || request != self->m_request)
            return;
        self->m_filesSkeleton->stop();
        self->m_files->setFiles(files);
        self->updateFileCount();
        if (self->takeWantedFile(files))
            return;
        QString wanted = self->m_selection ? core::keptFileSelection(self->m_selection->file().path, files) : QString();
        if (wanted.isEmpty())
            wanted = self->m_selectedFilePath;
        QModelIndex target = self->m_files->indexForPath(wanted);
        if (!target.isValid())
            target = firstFile(*self->m_files);
        if (target.isValid())
            self->m_fileTree->selectionModel()->setCurrentIndex(target, QItemSelectionModel::ClearAndSelect);
        else {
            self->m_preview->setPath({});
            self->m_preview->showMessage(core::L(QStringLiteral("history.snapshotDidntChangeAnyFiles")));
        }
    });
    onFinished(this, operation, {}, [this, request](const core::UserFacingError &error) {
        if (request == m_request)
            m_filesSkeleton->stop();
        if (error.isError() && request == m_request)
            m_preview->showMessage(error.title(), error.message());
    });
}

void TimelineView::showHeader(const Header &header)
{
    m_detailsSkeleton->stop();
    m_snapshotTitle->setText(header.title);
    m_originalTitle->setText(header.original);
    m_originalTitle->setVisible(!header.original.isEmpty());
    m_kindIcon->setVisible(header.kept);
    const bool person = !header.kept && !header.author.isEmpty();
    m_avatar->setVisible(person);
    if (person)
        m_avatar->setPerson(header.author, header.email);
    m_meta->setText(header.meta);
    m_notUploaded->setVisible(header.notUploaded);
    m_notGotYet->setVisible(header.notGotYet);
    m_shortId->setText(header.shortId);
    m_shortId->setVisible(!header.shortId.isEmpty());
    m_description->setText(header.description);
    m_descriptionCard->setVisible(!header.description.isEmpty());
    m_facts->setText(header.facts);
    m_facts->setVisible(!header.facts.isEmpty());
}

void TimelineView::updateFileCount()
{
    const int count = int(m_files->files().size());
    m_filesLabel->setText(core::Ln(QStringLiteral("history.fileCount"), count, {{QStringLiteral("count"), count}}));
    if (m_showingKept) {
        m_meta->setText(core::L(QStringLiteral("history.metaKeptFiles"),
                                {{QStringLiteral("files"), m_filesLabel->text()},
                                 {QStringLiteral("ago"), TimelineDelegate::friendlyTime(m_kept.when, QDateTime::currentDateTime())},
                                 {QStringLiteral("reason"), KeptWorkText::reason(m_kept)}}));
    }
}

void TimelineView::showFilePreview(const QModelIndex &index)
{
    updateRestoreButton();
    const core::FileChange *file = m_files->fileAt(index);
    if (!file && index.data(core::FileTreeModel::FmodProjectRole).toBool()) {
        const QString folder = index.data(core::FileTreeModel::PathRole).toString();
        const int request = ++m_request;
        m_preview->showFmodProject(folder);
        QPointer<TimelineView> self(this);
        const auto shown = [self, request](const core::FmodFiles &files) {
            if (self && request == self->m_request)
                self->m_preview->showFmodChanges(files, filePaths(self->m_files->files()), &self->m_backend);
        };
        const auto operation = m_showingKept ? m_backend.loadPutAsideFmodChanges(folder, m_kept, shown, this)
                                             : m_backend.loadFmodChanges(folder, m_snapshot, shown, this);
        onFinished(this, operation, {}, [this, request](const core::UserFacingError &error) {
            if (error.isError() && request == m_request)
                m_preview->showMessage(error.title(), error.message());
        });
        return;
    }
    if (!file) {
        if (!index.isValid())
            return;
        QStringList inside;
        for (const core::FileChange &each : m_files->filesUnder(index))
            inside.append(each.path);
        m_preview->showFolder(index.data(core::FileTreeModel::PathRole).toString(),
                              index.data(core::FileTreeModel::FileCountRole).toInt(), inside);
        return;
    }
    m_selectedFilePath = file->path;
    if (m_selection)
        m_selection->setFile({core::FileSelection::Context::Snapshot, m_snapshot.id, file->path});
    m_preview->setPath(file->path);
    const int request = ++m_request;
    m_preview->showLoading();
    QPointer<TimelineView> self(this);
    const auto showResult = [self, request](const core::FileDiff &diff) {
        if (self && request == self->m_request)
            self->m_preview->showDiff(diff);
    };
    const auto operation = m_showingKept ? m_backend.loadPutAsideDiff(m_kept, *file, showResult, this)
                                         : m_backend.loadSnapshotDiff(m_snapshot, *file, showResult, this);
    onFinished(this, operation, {}, [this, request](const core::UserFacingError &error) {
        if (error.isError() && request == m_request)
            m_preview->showMessage(error.title(), error.message());
    });
}

void TimelineView::setPeople(const QList<core::NotePerson> &people)
{
    m_noteMentions->setPeople(people);
}

void TimelineView::updateNotesByFile()
{
    const bool onSnapshot = m_mode == Mode::CurrentVersion && !m_showingKept && !m_showingIncoming && !m_snapshot.id.isEmpty();
    const QList<core::Note> notes = onSnapshot ? m_state.notesOn(m_snapshot.id) : QList<core::Note>();
    m_files->setNoteCounts(m_showingKept || m_showingIncoming ? QHash<QString, int>() : m_state.noteCountsOn(m_snapshot.id));
    m_viewNotes->setVisible(!notes.isEmpty());
    if (!notes.isEmpty())
        m_viewNotes->setText(core::Ln(QStringLiteral("history.viewNotes"), int(notes.size()), {{QStringLiteral("count"), notes.size()}}));
}

void TimelineView::updateNoteBox()
{
    const bool onSnapshot = m_mode == Mode::CurrentVersion && !m_showingKept && !m_showingIncoming && !m_snapshot.id.isEmpty();
    if (m_noteFor != m_snapshot.id) {
        m_noteFor = m_snapshot.id;
        m_noteText->clear();
        closeNoteBox();
    }
    m_leaveNoteRow->setVisible(onSnapshot);
    m_noteBox->setVisible(onSnapshot && m_noteOpen);
    updateNotesByFile();
    const core::FileChange *file = m_files->fileAt(m_fileTree->currentIndex());
    m_noteAboutFile->setVisible(file != nullptr);
    if (file) {
        m_noteAboutFile->setText(core::L(QStringLiteral("notes.aboutFile"),
                                         {{QStringLiteral("file"), file->path.section(QLatin1Char('/'), -1)}}));
    } else {
        m_noteAboutFile->setChecked(false);
    }
}

void TimelineView::postNote()
{
    const QString text = m_noteRefs->storedText();
    if (text.isEmpty() || m_snapshot.id.isEmpty() || m_showingKept || m_showingIncoming)
        return;
    const core::FileChange *file = m_files->fileAt(m_fileTree->currentIndex());
    const QString about = file && m_noteAboutFile->isChecked() ? file->path : QString();
    m_notePost->setEnabled(false);
    QPointer<TimelineView> self(this);
    whenSucceeded(this, m_backend.addNote(m_snapshot, about, text, m_noteMentions->mentions()), [self] {
        if (!self)
            return;
        self->m_noteText->clear();
        self->m_noteRefs->clear();
        self->m_noteAboutFile->setChecked(false);
        self->closeNoteBox();
    });
}

void TimelineView::openNoteBox()
{
    m_noteOpen = true;
    m_leaveNote->hide();
    m_noteBox->show();
    m_noteText->setFocus();
}

void TimelineView::closeNoteBox()
{
    const bool draft = !m_noteText->text().trimmed().isEmpty();
    if (!draft)
        m_noteText->clear();
    m_leaveNote->setText(core::L(draft ? QStringLiteral("composer.editNoteDraft") : QStringLiteral("composer.leaveNote")));
    const bool hadFocus = m_noteBox->isAncestorOf(QApplication::focusWidget());
    m_noteOpen = false;
    m_noteBox->hide();
    m_leaveNote->show();
    if (hadFocus)
        m_leaveNote->setFocus();
}

bool TimelineView::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_noteText && event->type() == QEvent::KeyPress
        && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
        closeNoteBox();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void TimelineView::updateRestoreButton()
{
    updateNoteBox();
    const core::FileChange *file = m_files->fileAt(m_fileTree->currentIndex());
    m_restoreBar->setVisible(!m_showingKept && !m_showingIncoming);
    m_restore->setEnabled(file && !m_showingKept && !m_showingIncoming && file->kind != core::ChangeKind::Deleted);
}

QList<core::FileChange> TimelineView::selectedFiles() const
{
    QList<core::FileChange> files;
    QSet<QString> seen;
    for (const QModelIndex &index : m_fileTree->selectionModel()->selectedRows()) {
        for (const core::FileChange &file : m_files->filesUnder(index)) {
            if (!seen.contains(file.path)) {
                seen.insert(file.path);
                files.append(file);
            }
        }
    }
    return files;
}

void TimelineView::showFileContextMenu(const QPoint &position)
{
    showFileContextMenuIn(m_fileTree, position);
}

void TimelineView::showFileContextMenuIn(QAbstractItemView *view, const QPoint &position)
{
    const core::FileChange *file = m_files->fileAt(view->indexAt(position));
    if (!file)
        return;
    QList<core::FileChange> chosen{*file};
    const QList<core::FileChange> selected = selectedFiles();
    const bool several = selected.size() > 1
        && std::any_of(selected.cbegin(), selected.cend(), [file](const core::FileChange &one) { return one.path == file->path; });
    if (several) {
        chosen.clear();
        for (const core::FileChange &one : selected) {
            if (one.kind != core::ChangeKind::Deleted)
                chosen.append(one);
        }
    }
    QMenu menu(this);
    menu.setToolTipsVisible(true);
    QAction *restore = nullptr;
    if (!m_showingKept && !m_showingIncoming) {
        if (several) {
            restore = menu.addAction(core::Ln(QStringLiteral("history.restoreFilesHowHereMore"), chosen.size()));
            restore->setEnabled(!chosen.isEmpty());
        } else {
            restore = menu.addAction(core::L(QStringLiteral("history.restoreFileHowHereMore")));
            restore->setEnabled(file->kind != core::ChangeKind::Deleted);
            if (file->kind == core::ChangeKind::Deleted)
                restore->setToolTip(core::L(QStringLiteral("history.snapshotDeletedFileNoVersionHere")));
        }
        menu.addSeparator();
    }
    addFileOpenActions(menu, this, m_backend, m_platform, file->path);
    QAction *picked = menu.exec(view->viewport()->mapToGlobal(position));
    if (restore && picked == restore)
        confirmAndRestore(chosen);
}

void TimelineView::confirmAndRestore(const QList<core::FileChange> &files)
{
    if (files.isEmpty())
        return;
    const bool one = files.size() == 1;
    const QVariantMap names{{QStringLiteral("file"), core::PathUtils::displayPath(files.first().path)},
                            {QStringLiteral("snapshot"), m_snapshot.subject}};
    QMessageBox box(QMessageBox::Question, core::L(QStringLiteral("history.restoreFileQuestion")),
                    one ? core::L(QStringLiteral("history.makeFileLookExactlyLikeDidQuestion"), names)
                        : core::Ln(QStringLiteral("history.makeFilesLookExactlyLikeDidQuestion"), files.size(), names),
                    QMessageBox::Cancel, this);
    box.setInformativeText(core::L(one ? QStringLiteral("history.giteaseSavesNewSnapshotNothingHistory")
                                       : QStringLiteral("history.giteaseSavesNewSnapshotNothingHistoryFiles")));
    QPushButton *restore = box.addButton(core::L(one ? QStringLiteral("history.restoreFile") : QStringLiteral("history.restoreFiles")),
                                         QMessageBox::AcceptRole);
    box.setDefaultButton(restore);
    box.exec();
    if (box.clickedButton() != restore)
        return;
    QStringList paths;
    paths.reserve(files.size());
    for (const core::FileChange &file : files)
        paths.append(file.path);
    whenSucceeded(this, m_backend.restoreFilesFromSnapshot(m_snapshot, paths), [] {});
}

QList<TimelineView::RowAction> TimelineView::actionsForRow(int rowIndex)
{
    QList<RowAction> actions;
    const core::TimelineRow *row = m_model->rowAt(rowIndex);
    if (!row)
        return actions;

    if (row->isKept) {
        const core::PutAsideEntry entry = row->kept;
        if (entry.canBringBack()) {
            actions.append({core::L(QStringLiteral("bringBack.all")), core::L(QStringLiteral("bringBack.allTip")),
                            [this, entry] { BringBackDialog::bringBack(this, m_backend, entry, {}, m_undo); },
                            QStringLiteral("bring-back"), RowAction::Weight::Primary});
            const bool showsTheseFiles = m_showingKept && m_kept.ref == entry.ref && m_kept.id == entry.id;
            const int ticked = m_files->checkedCount();
            if (showsTheseFiles && ticked > 0 && ticked < m_files->files().size()) {
                actions.append({core::Ln(QStringLiteral("bringBack.selected"), ticked), core::L(QStringLiteral("bringBack.selectedTip")),
                                [this, entry] {
                                    QStringList paths;
                                    for (const core::FileChange &file : m_files->checkedFiles())
                                        paths.append(file.path);
                                    BringBackDialog::bringBack(this, m_backend, entry, paths, m_undo);
                                },
                                QStringLiteral("bring-back")});
            }
        }
        // Forgetting kept work cannot be undone, so it waits behind the destructive switch
        // (docs/01). Bringing it back never does.
        if (m_settings.destructiveActionsEnabled()) {
            actions.append({core::L(QStringLiteral("history.forgetMore")), core::L(QStringLiteral("history.throwKeptWorkAwayGood")),
                            [this, entry] { PutAsideView::confirmAndForget(this, m_backend, entry); },
                            QStringLiteral("discard"), RowAction::Weight::Danger});
        }
        return actions;
    }

    const core::Timeline &timeline = m_model->timeline();
    const core::Snapshot snapshot = row->snapshot;
    const core::TimelineLane &lane = timeline.lanes[row->lane];
    const core::RepoStatus &status = m_state.status();
    const QString currentVersion = status.detached ? QString() : status.versionName;

    if (timeline.headRow != rowIndex) {
        actions.append({core::L(QStringLiteral("history.goBackSnapshot")),
                        core::L(QStringLiteral("history.filesLookExactlyLikeDidHere")),
                        [this, snapshot] { whenSucceeded(this, m_backend.visitSnapshot(snapshot), [] {}); },
                        QStringLiteral("restore")});
        actions.last().tourAnchor = QStringLiteral("history.goBack");
    }
    if (m_mode == Mode::CurrentVersion && (row->notUploaded || !status.hasOnlineCopy()) && !currentVersion.isEmpty()) {
        actions.append({core::L(QStringLiteral("history.fixWordingMore")), core::L(QStringLiteral("history.fixWordingHint")),
                        [this, snapshot, currentVersion] {
                            FixWordingDialog dialog(snapshot, this);
                            if (dialog.exec() != QDialog::Accepted)
                                return;
                            auto tips = std::make_shared<std::pair<QString, QString>>();
                            whenSucceeded(this, m_backend.fixSnapshotWording(snapshot, dialog.message(),
                                                                             [tips](const QString &before, const QString &after) {
                                                                                 *tips = {before, after};
                                                                             }),
                                          [this, tips, currentVersion] {
                                              if (!m_undo || tips->first.isEmpty())
                                                  return;
                                              m_undo(core::L(QStringLiteral("history.wordingFixed")), [this, tips, currentVersion] {
                                                  whenSucceeded(this, m_backend.undoFixWording(currentVersion, tips->second, tips->first), [] {});
                                              });
                                          });
                        },
                        QStringLiteral("rename")});
    }
    if (m_mode == Mode::CurrentVersion && !currentVersion.isEmpty() && !snapshot.isMerge() && !core::isNoteSnapshot(snapshot)) {
        actions.append({core::L(QStringLiteral("history.reverseMore")), core::L(QStringLiteral("history.reverseHint")),
                        [this, snapshot] {
                            const QString title = m_state.correctionFor(snapshot.id).isEmpty()
                                ? core::SnapshotTags::shownTitle(snapshot.subject) : m_state.correctionFor(snapshot.id);
                            const auto answer = QMessageBox::question(this, core::L(QStringLiteral("history.reverseWindow")),
                                core::L(QStringLiteral("history.reverseQuestion"), {{QStringLiteral("title"), title}}),
                                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Yes);
                            if (answer == QMessageBox::Yes)
                                whenSucceeded(this, m_backend.reverseSnapshot(snapshot), [] {});
                        },
                        QStringLiteral("undo")});
    }
    // Offered only while every later snapshot is on this computer alone: the nearest later one
    // says so for all of them (docs/05).
    const core::TimelineRow *later = nullptr;
    for (int above = rowIndex - 1; above >= 0 && !later; --above) {
        const core::TimelineRow *candidate = m_model->rowAt(above);
        if (candidate && !candidate->isKept && !candidate->notGotYet)
            later = candidate;
    }
    if (m_mode == Mode::CurrentVersion && !currentVersion.isEmpty() && later && (later->notUploaded || !status.hasOnlineCopy())) {
        actions.append({core::L(QStringLiteral("history.rewindMore")), core::L(QStringLiteral("history.rewindHint")),
                        [this, snapshot, currentVersion] { confirmAndRewind(this, m_backend, snapshot, currentVersion, m_undo); },
                        QStringLiteral("history")});
        actions.last().tourAnchor = QStringLiteral("history.rewind");
    }
    // What others already have changes only in Advanced mode, behind a warning (docs/05).
    if (m_mode == Mode::CurrentVersion && !currentVersion.isEmpty() && later && !later->notUploaded && status.hasOnlineCopy()
        && m_settings.advancedMode()) {
        actions.append({core::L(QStringLiteral("history.rewindOnlineMore")), core::L(QStringLiteral("history.rewindOnlineHint")),
                        [this, snapshot, currentVersion] { confirmAndRewindForEveryone(this, m_backend, snapshot, currentVersion, m_undo); },
                        QStringLiteral("history"), RowAction::Weight::Danger});
    }
    if (m_mode == Mode::CurrentVersion && !row->notUploaded && status.hasOnlineCopy() && m_settings.advancedMode()
        && !currentVersion.isEmpty()) {
        actions.append({core::L(QStringLiteral("history.fixOnlineWordingMore")), core::L(QStringLiteral("history.fixOnlineWordingHint")),
                        [this, snapshot, currentVersion] {
                            FixWordingDialog dialog(snapshot, this);
                            dialog.setWindowTitle(core::L(QStringLiteral("history.fixOnlineWordingWindow")));
                            if (dialog.exec() != QDialog::Accepted)
                                return;
                            bool ok = false;
                            const QString typed = QInputDialog::getText(this, core::L(QStringLiteral("history.fixOnlineWordingWindow")),
                                core::L(QStringLiteral("history.fixOnlineWordingConfirm"), {{QStringLiteral("version"), currentVersion}}),
                                QLineEdit::Normal, QString(), &ok);
                            if (!ok || typed.trimmed() != currentVersion)
                                return;
                            whenSucceeded(this, m_backend.fixOnlineSnapshotWording(snapshot, dialog.message(),
                                                                                   core::L(QStringLiteral("history.fixOnlineWordingReason"))),
                                          [] {});
                        },
                        QStringLiteral("rename"), RowAction::Weight::Danger, RowAction::Line::Wording});
    }
    if (m_mode == Mode::CurrentVersion && !row->notUploaded && status.hasOnlineCopy()) {
        actions.append({core::L(QStringLiteral("history.correctTitleMore")), core::L(QStringLiteral("history.correctTitleHint")),
                        [this, snapshot] {
                            bool ok = false;
                            const QString current = m_state.correctionFor(snapshot.id).isEmpty()
                                ? core::SnapshotTags::shownTitle(snapshot.subject) : m_state.correctionFor(snapshot.id);
                            const QString title = QInputDialog::getText(this, core::L(QStringLiteral("history.correctTitleWindow")),
                                                                        core::L(QStringLiteral("history.correctTitleIntro")),
                                                                        QLineEdit::Normal, current, &ok).trimmed();
                            if (ok && !title.isEmpty() && title != current)
                                whenSucceeded(this, m_backend.correctSnapshotTitle(snapshot, title), [] {});
                        },
                        QStringLiteral("rename"), RowAction::Weight::Normal, RowAction::Line::Wording});
    }
    actions.append({core::L(QStringLiteral("history.startNewVersionHereMore")),
                    core::L(QStringLiteral("history.trySomethingDifferentStartingSnapshotVersion")),
                    [this, snapshot] {
                        const QString name = VersionNameDialog::ask(this, core::L(QStringLiteral("history.startNewVersion")),
                            core::L(QStringLiteral("history.newVersionStartsSnapshotVersionYoure"), {{QStringLiteral("snapshot"), snapshot.subject}}),
                            core::VersionNames::suggestionFromSubject(snapshot.subject), core::L(QStringLiteral("history.startVersion")));
                        if (!name.isEmpty())
                            whenSucceeded(this, m_backend.createVersion(name, snapshot.id), [] {});
                    },
                    QStringLiteral("new-version")});

    if (m_mode == Mode::AllVersions && lane.fromVersion && lane.name != currentVersion) {
        const QString version = lane.name;
        actions.append({core::L(QStringLiteral("history.switchVersion"), {{QStringLiteral("version"), version}}),
                        core::L(QStringLiteral("history.workVersionInsteadUnsavedWorkKept"), {{QStringLiteral("version"), version}}),
                        [this, version] { switchTo(version); },
                        QStringLiteral("switch-to")});
        if (!currentVersion.isEmpty()) {
            actions.append({core::L(QStringLiteral("history.bringVersionIntoVersionMore"), {{QStringLiteral("version"), version}, {QStringLiteral("version2"), currentVersion}}),
                            core::L(QStringLiteral("history.copySnapshotsVersionIntoVersionYoull"), {{QStringLiteral("version"), version}, {QStringLiteral("version2"), currentVersion}}),
                            [this, version] { bringIn(version); },
                            QStringLiteral("bring-in")});
            actions.append({core::L(QStringLiteral("history.lineUpWithMore"), {{QStringLiteral("version"), version}, {QStringLiteral("version2"), currentVersion}}),
                            core::L(QStringLiteral("history.lineUpWithHint"), {{QStringLiteral("version"), version}, {QStringLiteral("version2"), currentVersion}}),
                            [this, version] { emit lineUpRequested({version}); },
                            QStringLiteral("line-up")});
        }
    }
    return actions;
}

void TimelineView::setFileSource(std::function<QStringList()> firstFiles, std::function<QStringList()> allFiles)
{
    m_noteRefs->setSource(std::move(firstFiles), std::move(allFiles));
}

void TimelineView::showSnapshotFile(const QString &snapshotId, const QString &path)
{
    m_wantedFile = path;
    showSnapshotById(snapshotId);
}

bool TimelineView::takeWantedFile(const QList<core::FileChange> &files)
{
    if (m_wantedFile.isEmpty())
        return false;
    const QString wanted = std::exchange(m_wantedFile, QString());
    const bool there = std::any_of(files.cbegin(), files.cend(), [&wanted](const core::FileChange &file) { return file.path == wanted; });
    if (!there) {
        emit fileNotInSnapshot(wanted);
        return false;
    }
    const QModelIndex target = m_files->indexForPath(wanted);
    m_fileTree->selectionModel()->setCurrentIndex(target, QItemSelectionModel::ClearAndSelect);
    m_fileTree->scrollTo(target);
    return true;
}

core::Snapshot TimelineView::shownSnapshot() const
{
    return m_showingKept || m_showingIncoming ? core::Snapshot() : m_snapshot;
}

void TimelineView::setSync(const QString &text, const QString &iconName, bool enabled, const QString &toolTip)
{
    m_syncText = text;
    m_syncIcon = iconName;
    m_syncEnabled = enabled;
    m_syncTip = toolTip;
    if (m_incomingSync) {
        m_incomingSync->setText(text);
        m_incomingSync->setIconName(iconName);
        m_incomingSync->setEnabled(enabled);
        m_incomingSync->setToolTip(toolTip);
    }
}

void TimelineView::rebuildActionButtons(int row)
{
    // deleteLater: a button may be the one that was just clicked.
    while (QLayoutItem *item = m_actionsLayout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    const core::TimelineRow *info = m_model->rowAt(row);
    m_hereLine->setVisible(info && !info->isKept && m_model->timeline().headRow == row);
    if (m_showTags)
        m_showTags();
    if (!info) {
        m_actions->hide();
        return;
    }
    // One line per kind: the snapshot's own actions, then its wording; notes have their row below.
    QList<RowAction> actions = actionsForRow(row);
    // Within a line, a red button (it changes what others have) sits at the right end.
    std::stable_sort(actions.begin(), actions.end(), [](const RowAction &a, const RowAction &b) {
        const auto rank = [](const RowAction &one) { return std::pair(int(one.line), one.weight == RowAction::Weight::Danger); };
        return rank(a) < rank(b);
    });
    bool brokeLine = false;
    for (const RowAction &action : std::as_const(actions)) {
        if (action.line == RowAction::Line::Wording && !brokeLine && m_actionsLayout->count() > 0) {
            m_actionsLayout->addLineBreak();
            brokeLine = true;
        }
        const PillButton::Variant variant = action.weight == RowAction::Weight::Primary  ? PillButton::Variant::Primary
                                            : action.weight == RowAction::Weight::Danger ? PillButton::Variant::Danger
                                                                                         : PillButton::Variant::Secondary;
        auto *button = new PillButton(action.text, variant, m_actions);
        if (!action.icon.isEmpty())
            button->setIconName(action.icon);
        button->setToolTip(action.toolTip);
        markTourAnchor(button, action.tourAnchor);
        connect(button, &QPushButton::clicked, this, action.run);
        m_actionsLayout->addWidget(button);
    }
    m_actions->show();
}

QString TimelineView::shownSnapshotId() const
{
    return m_snapshot.id;
}

void TimelineView::showTimelineMenu(const QPoint &position)
{
    const QModelIndex index = m_list->indexAt(position);
    if (index.isValid())
        showRowMenu(index.row(), m_list->viewport()->mapToGlobal(position));
}

void TimelineView::showRowMenu(int row, const QPoint &globalPosition)
{
    const QList<RowAction> actions = actionsForRow(row);
    if (actions.isEmpty())
        return;
    QMenu menu(this);
    menu.setToolTipsVisible(true);
    QList<std::pair<QAction *, std::function<void()>>> runs;
    for (const RowAction &action : actions) {
        QAction *item = menu.addAction(action.text);
        item->setToolTip(action.toolTip);
        runs.append({item, action.run});
    }
    const QAction *chosen = menu.exec(globalPosition);
    for (const auto &[item, run] : std::as_const(runs)) {
        if (item == chosen) {
            run();
            return;
        }
    }
}

} // namespace gitease::ui
