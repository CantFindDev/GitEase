#include "ui/widgets/DiffView.h"

#include "app/settings/AppSettings.h"
#include "core/service/IGitBackend.h"
#include "core/fs/PathUtils.h"
#include "core/i18n/Localization.h"
#include "core/parsing/DiffParser.h"
#include "core/model/SnapshotTags.h"
#include "core/preview/FileKinds.h"
#include "platform/IPlatform.h"
#include "ui/components/Buttons.h"
#include "ui/components/Feedback.h"
#include "ui/components/Skeleton.h"
#include "ui/components/FileRefCompleter.h"
#include "ui/components/ZoomControls.h"
#include "ui/shell/WindowFrame.h"
#include "ui/OperationFeedback.h"
#include "core/service/RepositoryState.h"
#include "ui/preview/ThumbnailService.h"
#include "ui/shell/Shortcuts.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/BinaryCard.h"
#include "ui/widgets/FileVersionDelegate.h"
#include "ui/widgets/AudioCompareView.h"
#include "ui/widgets/ImageCompareView.h"
#include "ui/widgets/MidiRollView.h"
#include "ui/widgets/NoteCardView.h"
#include "ui/widgets/ModelCompareView.h"
#include "ui/widgets/ShaderGraphView.h"
#include "ui/widgets/FmodChangesView.h"
#include "core/preview/ShaderGraph.h"
#include "core/preview/UnityMaterial.h"
#include "ui/widgets/TextDiffView.h"
#include "ui/widgets/TimelineDelegate.h"
#include "ui/widgets/VideoCompareView.h"
#include "ui/tutorial/TourAnchor.h"

#include <QPointer>
#include <QtConcurrent>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <QBuffer>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QMessageBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QListView>
#include <QLocale>
#include <QStandardItemModel>
#include <QMenu>
#include <QMenuBar>
#include <QMainWindow>
#include <QApplication>
#include <QLineEdit>
#include <QKeyEvent>
#include <QScreen>
#include <QScrollArea>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace gitease::ui {
namespace {

/// The folder grid: this many thumbnails across and down (docs/ui/06 §8).
constexpr int kFolderGridColumns = 4;
constexpr int kFolderGridRows = 2;
/// How many of a folder's files are measured to find its biggest pictures; more are left out.
constexpr int kFolderGridMaxFilesLooked = 2000;
/// How many of a file's past versions get a thumbnail in the version picker, newest first.
constexpr int kMaxVersionThumbnails = 12;
/// How many of the notes about a file the Inspector lists, the newest ones.
constexpr int kMaxInspectorNotes = 5;

/// How long a load may take before the spinner appears, so a fast one never flashes (docs/ui/06 §3).
constexpr int kSpinnerDelayMs = 150;
/// The most of the Inspector's height the versions and details take by themselves.
constexpr qreal kLowerShare = 0.45;
/// The thumbnail asked for the binary card, in device pixels: its 96-pixel picture at twice the density.
constexpr int kCardPictureSide = 192;
/// How many of a file's versions are read (IGitBackend::loadFileHistory's default); a shorter
/// history reaches back to the snapshot that made the file.
constexpr qsizetype kFileHistoryLimit = 200;
/// The share of the screen a pop-out window takes.
constexpr qreal kPopOutShare = 0.8;

/// What a file's size did, in words: "was 3.9 MB → now 4.1 MB · 200 kB bigger", or one side alone.
QString sizeSummary(const core::FileDiff &diff)
{
    const QLocale locale;
    const auto readable = [&locale](qint64 bytes) {
        return locale.formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
    };
    if (diff.beforeSize >= 0 && diff.afterSize >= 0) {
        const QString summary = core::L(QStringLiteral("preview.sizeWasNow"),
                                        {{QStringLiteral("before"), readable(diff.beforeSize)},
                                         {QStringLiteral("after"), readable(diff.afterSize)}});
        const qint64 difference = diff.afterSize - diff.beforeSize;
        QString change;
        if (difference > 0)
            change = core::L(QStringLiteral("preview.sizeBiggerBy"), {{QStringLiteral("size"), readable(difference)}});
        else if (difference < 0)
            change = core::L(QStringLiteral("preview.sizeSmallerBy"), {{QStringLiteral("size"), readable(-difference)}});
        else
            change = core::L(QStringLiteral("preview.sizeSame"));
        return summary + QStringLiteral("   ·   ") + change;
    }
    if (diff.beforeSize >= 0)
        return core::L(QStringLiteral("preview.sizeBefore"), {{QStringLiteral("size"), readable(diff.beforeSize)}});
    if (diff.afterSize >= 0)
        return core::L(QStringLiteral("preview.sizeNow"), {{QStringLiteral("size"), readable(diff.afterSize)}});
    return {};
}

/// A picture's width and height read from its header, or an invalid size.
QSize pictureSize(const QByteArray &data)
{
    if (data.isEmpty())
        return {};
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    return reader.size();
}

/// "2048 × 2048".
QString sizeWords(const QSize &size)
{
    return core::L(QStringLiteral("inspector.dimensionsValue"),
                   {{QStringLiteral("width"), size.width()}, {QStringLiteral("height"), size.height()}});
}

/// The icon and word for where a file stands (docs/ui/06 §2).
std::pair<QString, QString> stateOf(core::ChangeKind kind)
{
    switch (kind) {
    case core::ChangeKind::New:
        return {QStringLiteral("file-new"), core::L(QStringLiteral("inspector.state.new"))};
    case core::ChangeKind::Modified:
        return {QStringLiteral("file-edited"), core::L(QStringLiteral("inspector.state.modified"))};
    case core::ChangeKind::Deleted:
        return {QStringLiteral("file-deleted"), core::L(QStringLiteral("inspector.state.deleted"))};
    case core::ChangeKind::Renamed:
        return {QStringLiteral("file-renamed"), core::L(QStringLiteral("inspector.state.renamed"))};
    case core::ChangeKind::Conflicted:
        return {QStringLiteral("conflict"), core::L(QStringLiteral("inspector.state.conflicted"))};
    case core::ChangeKind::LeftOut:
        return {QStringLiteral("eye-off"), core::L(QStringLiteral("inspector.state.leftOut"))};
    }
    return {};
}

/// A Unity project's files by their id (UnityMaterials::assetsByGuid), by the project's folder.
QHash<QString, QHash<QString, QString>> &unityAssets()
{
    static QHash<QString, QHash<QString, QString>> known;
    return known;
}

/// Reads the files of the project in `root` by their id in the background, once per project, and
/// calls `ready` on `owner`'s thread when they are in unityAssets(); nothing when they already are.
void readUnityAssets(QObject *owner, const QString &root, const std::function<void()> &ready)
{
    if (root.isEmpty() || unityAssets().contains(root))
        return;
    auto *watcher = new QFutureWatcher<QHash<QString, QString>>(owner);
    QObject::connect(watcher, &QFutureWatcher<QHash<QString, QString>>::finished, owner, [watcher, root, ready] {
        unityAssets().insert(root, watcher->result());
        watcher->deleteLater();
        ready();
    });
    watcher->setFuture(QtConcurrent::run([root] { return core::UnityMaterials::assetsByGuid(root); }));
}

} // namespace

DiffView::DiffView(app::AppSettings *settings, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
    , m_header(new QWidget(this))
    , m_name(new QLabel(m_header))
    , m_stateIcon(new QLabel(m_header))
    , m_where(new QLabel(m_header))
    , m_zoom(new ZoomControls(QStringLiteral("zoomIn"), QStringLiteral("zoomOut"), QStringLiteral("zoomFit"), this))
    , m_moreButton(new IconButton(QStringLiteral("more"), core::L(QStringLiteral("inspector.more")), m_header))
    , m_popOutButton(new IconButton(QStringLiteral("pop-out"), core::L(QStringLiteral("inspector.popOut")), m_header))
    , m_closeButton(new IconButton(QStringLiteral("close"), core::L(QStringLiteral("inspector.close")), m_header))
    , m_split(new QSplitter(Qt::Vertical, this))
    , m_toolbar(new QWidget(this))
    , m_renderedButton(new QToolButton(m_toolbar))
    , m_sourceButton(new QToolButton(m_toolbar))
    , m_renderedView(new QTextBrowser(this))
    , m_caption(new QLabel(this))
    , m_stack(new QStackedWidget(this))
    , m_messagePage(new QWidget(m_stack))
    , m_messageIcon(new QLabel(m_messagePage))
    , m_skeleton(new Skeleton(Skeleton::Shape::Preview, this))
    , m_messageTitle(new QLabel(m_messagePage))
    , m_messageDetails(new QLabel(m_messagePage))
    , m_notesSection(new QWidget(this))
    , m_notesList(new QVBoxLayout)
    , m_leaveNoteRow(new QWidget(this))
    , m_leaveNote(new PillButton(core::L(QStringLiteral("composer.leaveNote")), PillButton::Variant::Ghost, m_leaveNoteRow))
    , m_noteBox(new QWidget(this))
    , m_noteText(new QLineEdit(m_noteBox))
    , m_notePost(new PillButton(core::L(QStringLiteral("notes.post")), PillButton::Variant::Primary, m_noteBox))
    , m_noteRefs(new FileRefCompleter(m_noteText))
    , m_folderGrid(new QWidget(m_messagePage))
    , m_text(new TextDiffView(m_stack))
    , m_images(new ImageCompareView(m_stack))
    , m_card(new BinaryCard(m_stack))
    , m_versions(new QWidget(this))
    , m_versionStatusIcon(new QLabel(m_versions))
    , m_versionStatus(new QLabel(m_versions))
    , m_versionPicker(new QComboBox(m_versions))
    , m_versionActions(new QWidget(m_versions))
    , m_bringBackVersion(new PillButton(QString(), PillButton::Variant::Secondary, m_versionActions))
    , m_bringBackCopy(new PillButton(core::L(QStringLiteral("inspector.versions.copy")), PillButton::Variant::Secondary, m_versionActions))
    , m_lower(new QScrollArea(this))
    , m_details(new QGridLayout)
    , m_extraSlot(new QVBoxLayout)
    , m_spinnerDelay(new QTimer(this))
{
    markTourAnchor(this, QStringLiteral("viewer"));
    QFont nameFont = themeFont(QStringLiteral("lg"));
    nameFont.setBold(true);
    m_name->setFont(nameFont);
    m_name->setTextFormat(Qt::RichText);
    m_name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_where->setFont(themeFont(QStringLiteral("sm")));
    m_where->setForegroundRole(QPalette::PlaceholderText);
    m_where->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    connect(m_zoom, &ZoomControls::fitRequested, this, [this] { setViewerZoom(0); });
    connect(m_zoom, &ZoomControls::zoomToRequested, this, [this](qreal zoom) { setViewerZoom(zoom); });
    connect(m_zoom, &ZoomControls::zoomInRequested, this, [this] {
        if (const qreal zoom = viewerZoom(); zoom > 0)
            setViewerZoom(zoom * 1.25);
    });
    connect(m_zoom, &ZoomControls::zoomOutRequested, this, [this] {
        if (const qreal zoom = viewerZoom(); zoom > 0)
            setViewerZoom(zoom / 1.25);
    });
    m_zoom->hide();
    m_images->setZoomControls(m_zoom);
    connect(m_images, &ImageCompareView::zoomChanged, this, &DiffView::updateZoomReadout);
    Shortcuts::add(this, QStringLiteral("zoomFit"), Qt::WidgetWithChildrenShortcut, [this] { setViewerZoom(0); });
    Shortcuts::add(this, QStringLiteral("zoomLifeSize"), Qt::WidgetWithChildrenShortcut, [this] { setViewerZoom(1); });
    Shortcuts::add(this, QStringLiteral("zoomIn"), Qt::WidgetWithChildrenShortcut, [this] {
        if (const qreal zoom = viewerZoom(); zoom > 0)
            setViewerZoom(zoom * 1.25);
    });
    Shortcuts::add(this, QStringLiteral("zoomOut"), Qt::WidgetWithChildrenShortcut, [this] {
        if (const qreal zoom = viewerZoom(); zoom > 0)
            setViewerZoom(zoom / 1.25);
    });

    auto *moreMenu = new QMenu(m_moreButton);
    connect(moreMenu, &QMenu::aboutToShow, this, [this, moreMenu] {
        moreMenu->clear();
        const QString onDisk = fileOnDisk();
        QAction *open = moreMenu->addAction(themeIcon(QStringLiteral("external-link")), core::L(QStringLiteral("inspector.openMenu")),
                                            this, [onDisk] { QDesktopServices::openUrl(QUrl::fromLocalFile(onDisk)); });
        open->setEnabled(!onDisk.isEmpty());
        if (m_edit) {
            QAction *editHere = moreMenu->addAction(themeIcon(QStringLiteral("edit-file")), core::L(QStringLiteral("changes.editHereMore")),
                                                    this, [this, onDisk] { m_edit(onDisk); });
            editHere->setEnabled(!onDisk.isEmpty() && QFileInfo(onDisk).isFile());
        }
        if (m_platform) {
            QAction *reveal = moreMenu->addAction(themeIcon(QStringLiteral("open-folder")), core::L(QStringLiteral("inspector.showInFolder")),
                                                  this, [this, onDisk] { m_platform->revealInFileManager(onDisk); });
            reveal->setEnabled(!onDisk.isEmpty());
        }
        if (m_hasDiff && m_diff.kind == core::FileDiff::Kind::Image) {
            moreMenu->addAction(themeIcon(QStringLiteral("copy")), core::L(QStringLiteral("inspector.copyPicture")), this, [this] {
                const QByteArray &picture = m_diff.afterData.isEmpty() ? m_diff.beforeData : m_diff.afterData;
                QGuiApplication::clipboard()->setImage(QImage::fromData(picture));
            });
        }
    });
    connect(m_moreButton, &QToolButton::clicked, this, [this, moreMenu] {
        moreMenu->popup(m_moreButton->mapToGlobal(QPoint(0, m_moreButton->height())));
    });
    connect(m_popOutButton, &QToolButton::clicked, this, &DiffView::popOut);
    markTourAnchor(m_closeButton, QStringLiteral("viewer.close"));
    connect(m_closeButton, &QToolButton::clicked, this, [this] {
        showEmpty();
        emit closeRequested();
    });

    auto *nameRow = new QHBoxLayout;
    nameRow->setContentsMargins(0, 0, 0, 0);
    nameRow->setSpacing(themeSpace(QStringLiteral("xs")));
    nameRow->addWidget(m_name, 1);
    nameRow->addWidget(m_moreButton);
    nameRow->addWidget(m_popOutButton);
    nameRow->addWidget(m_closeButton);
    auto *whereRow = new QHBoxLayout;
    whereRow->setContentsMargins(0, 0, 0, 0);
    whereRow->setSpacing(themeSpace(QStringLiteral("xs")));
    whereRow->addWidget(m_stateIcon);
    whereRow->addWidget(m_where, 1);
    auto *headerLayout = new QVBoxLayout(m_header);
    headerLayout->setContentsMargins(0, 0, 0, themeSpace(QStringLiteral("xs")));
    headerLayout->setSpacing(0);
    headerLayout->addLayout(nameRow);
    headerLayout->addLayout(whereRow);
    m_header->hide();

    m_renderedButton->setText(core::L(QStringLiteral("preview.rendered")));
    m_renderedButton->setToolTip(core::L(QStringLiteral("preview.renderedHint")));
    m_renderedButton->setIcon(themeIcon(QStringLiteral("markdown")));
    m_sourceButton->setText(core::L(QStringLiteral("preview.source")));
    m_sourceButton->setToolTip(core::L(QStringLiteral("preview.sourceHint")));
    m_sourceButton->setIcon(themeIcon(QStringLiteral("file-code")));
    for (QToolButton *button : {m_renderedButton, m_sourceButton}) {
        button->setCheckable(true);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setAutoRaise(true);
        connect(button, &QToolButton::clicked, this, [this, button] {
            m_rendered = button == m_renderedButton;
            if (m_settings)
                m_settings->setShowsRendered(core::fileEnding(m_diff.file.path), m_rendered);
            updateRenderToggle();
            showChosenView();
        });
    }
    auto *toolbarRow = new QHBoxLayout(m_toolbar);
    toolbarRow->setContentsMargins(0, 0, 0, 0);
    toolbarRow->setSpacing(themeSpace(QStringLiteral("xs")));
    toolbarRow->addWidget(m_renderedButton);
    toolbarRow->addWidget(m_sourceButton);
    toolbarRow->addStretch();
    m_toolbar->hide();

    QFont titleFont = themeFont(QStringLiteral("lg"));
    titleFont.setBold(true);
    m_messageTitle->setFont(titleFont);
    for (QLabel *label : {m_messageTitle, m_messageDetails}) {
        label->setAlignment(Qt::AlignCenter);
        label->setWordWrap(true);
    }
    m_messageDetails->setForegroundRole(QPalette::PlaceholderText);
    m_messageIcon->setAlignment(Qt::AlignCenter);
    auto *messageLayout = new QVBoxLayout(m_messagePage);
    messageLayout->addStretch();
    messageLayout->addWidget(m_messageIcon, 0, Qt::AlignHCenter);
    messageLayout->addWidget(m_messageTitle);
    messageLayout->addWidget(m_messageDetails);
    auto *grid = new QGridLayout(m_folderGrid);
    grid->setContentsMargins(0, themeSpace(QStringLiteral("md")), 0, 0);
    grid->setSpacing(themeSpace(QStringLiteral("sm")));
    const int tile = Theme::instance().size(QStringLiteral("thumb.card"), 96);
    for (int i = 0; i < kFolderGridColumns * kFolderGridRows; ++i) {
        auto *cell = new QLabel(m_folderGrid);
        cell->setFixedSize(tile, tile);
        cell->setAlignment(Qt::AlignCenter);
        cell->setAutoFillBackground(true);
        cell->setBackgroundRole(QPalette::Base);
        grid->addWidget(cell, i / kFolderGridColumns, i % kFolderGridColumns);
        m_folderTiles.append(cell);
    }
    m_folderGrid->hide();
    messageLayout->addWidget(m_folderGrid, 0, Qt::AlignHCenter);
    messageLayout->addStretch();
    messageLayout->setContentsMargins(themeSpace(QStringLiteral("xl")), themeSpace(QStringLiteral("lg")),
                                      themeSpace(QStringLiteral("xl")), themeSpace(QStringLiteral("lg")));
    m_stack->addWidget(m_skeleton);
    m_spinnerDelay->setSingleShot(true);
    m_spinnerDelay->setInterval(kSpinnerDelayMs);
    connect(m_spinnerDelay, &QTimer::timeout, this, [this] { m_stack->setCurrentWidget(m_skeleton); });

    m_renderedView->setOpenExternalLinks(true);
    m_renderedView->setFrameShape(QFrame::NoFrame);
    m_stack->addWidget(m_messagePage);
    m_stack->addWidget(m_text);
    m_stack->addWidget(m_images);
    m_stack->addWidget(m_renderedView);
    m_stack->addWidget(m_card);
    connect(&ThumbnailService::instance(), &ThumbnailService::ready, this, [this](const QString &path) {
        if (!m_cardPicturePath.isEmpty() && path == m_cardPicturePath && m_stack->currentWidget() == m_card)
            showCardPicture();
        if (m_folderGrid->isVisible() && m_folderPictures.contains(path))
            fillFolderGrid();
        if (m_versions->isVisible() && (path == fileOnDisk() || std::find(m_versionFiles.cbegin(), m_versionFiles.cend(), path) != m_versionFiles.cend()))
            updateVersionIcons();
    });
    connect(m_card, &BinaryCard::openRequested, this, [this] {
        if (const QString onDisk = fileOnDisk(); !onDisk.isEmpty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(onDisk));
    });

    m_caption->setForegroundRole(QPalette::PlaceholderText);
    m_caption->hide();
    auto *viewer = new QWidget(m_split);
    auto *viewerLayout = new QVBoxLayout(viewer);
    viewerLayout->setContentsMargins(0, 0, 0, 0);
    viewerLayout->addWidget(m_toolbar);
    viewerLayout->addWidget(m_caption);
    viewerLayout->addWidget(m_stack, 1);

    auto *lowerBody = new QWidget(m_lower);
    auto *lowerLayout = new QVBoxLayout(lowerBody);
    const int lowerPad = themeSpace(QStringLiteral("md"));
    lowerLayout->setContentsMargins(lowerPad, lowerPad, lowerPad, lowerPad);
    lowerLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    QFont headingFont = themeFont(QStringLiteral("sm"));
    headingFont.setBold(true);

    auto *versionsHeading = new QLabel(core::L(QStringLiteral("inspector.versions.heading")).toUpper(), m_versions);
    versionsHeading->setFont(headingFont);
    versionsHeading->setForegroundRole(QPalette::PlaceholderText);
    m_versionStatus->setWordWrap(true);
    auto *statusRow = new QHBoxLayout;
    statusRow->setContentsMargins(0, 0, 0, 0);
    statusRow->setSpacing(themeSpace(QStringLiteral("xs")));
    statusRow->addWidget(m_versionStatusIcon);
    statusRow->addWidget(m_versionStatus, 1);
    m_versionPicker->setAccessibleName(core::L(QStringLiteral("inspector.versions.pickerName")));
    m_versionPicker->setToolTip(core::L(QStringLiteral("inspector.versions.pickerHint")));
    m_versionPicker->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_versionPicker->setMinimumContentsLength(12);
    m_versionPicker->setIconSize(QSize(Theme::instance().size(QStringLiteral("thumb.rail"), 20),
                                       Theme::instance().size(QStringLiteral("thumb.rail"), 20)));
    auto *versionList = new QListView(m_versionPicker);
    versionList->setMouseTracking(true);
    versionList->setUniformItemSizes(false);
    versionList->setItemDelegate(new FileVersionDelegate(versionList));
    m_versionPicker->setView(versionList);
    m_versionPicker->setItemDelegate(versionList->itemDelegate());
    m_versionPicker->setMaxVisibleItems(9);
    connect(m_versionPicker, &QComboBox::activated, this, &DiffView::pickVersion);
    m_bringBackVersion->setIconName(QStringLiteral("restore"));
    m_bringBackVersion->setToolTip(core::L(QStringLiteral("inspector.versions.bringBackTip")));
    m_bringBackCopy->setIconName(QStringLiteral("copy"));
    m_bringBackCopy->setToolTip(core::L(QStringLiteral("inspector.versions.copyTip")));
    connect(m_bringBackVersion, &QPushButton::clicked, this, [this] {
        const core::FileVersion *version = pickedVersion();
        if (!version || !m_backend)
            return;
        const core::Snapshot *snapshot = &version->snapshot;
        QMessageBox box(QMessageBox::Question, core::L(QStringLiteral("history.restoreFileQuestion")),
                        core::L(QStringLiteral("history.makeFileLookExactlyLikeDidQuestion"),
                                {{QStringLiteral("file"), core::PathUtils::displayPath(m_path)}, {QStringLiteral("snapshot"), snapshot->subject}}),
                        QMessageBox::Cancel, this);
        box.setInformativeText(core::L(QStringLiteral("history.giteaseSavesNewSnapshotNothingHistory")));
        QPushButton *restore = box.addButton(core::L(QStringLiteral("history.restoreFile")), QMessageBox::AcceptRole);
        box.setDefaultButton(restore);
        box.exec();
        if (box.clickedButton() == restore)
            whenSucceeded(this, m_backend->restoreFileFromSnapshot(*snapshot, m_path, version->path), [] {});
    });
    connect(m_bringBackCopy, &QPushButton::clicked, this, [this] {
        if (const core::FileVersion *version = pickedVersion(); version && m_backend)
            whenSucceeded(this, m_backend->restoreFileAsCopy(version->snapshot, m_path, {}, version->path), [] {});
    });
    auto *actionsRow = new QHBoxLayout(m_versionActions);
    actionsRow->setContentsMargins(0, 0, 0, 0);
    actionsRow->setSpacing(themeSpace(QStringLiteral("xs")));
    actionsRow->addWidget(m_bringBackVersion);
    actionsRow->addWidget(m_bringBackCopy);
    actionsRow->addStretch();
    m_versionActions->hide();
    auto *versionsLayout = new QVBoxLayout(m_versions);
    versionsLayout->setContentsMargins(0, 0, 0, themeSpace(QStringLiteral("sm")));
    versionsLayout->setSpacing(themeSpace(QStringLiteral("xs")));
    versionsLayout->addWidget(versionsHeading);
    versionsLayout->addLayout(statusRow);
    versionsLayout->addWidget(m_versionPicker);
    versionsLayout->addWidget(m_versionActions);
    m_versions->setParent(lowerBody);
    m_versions->hide();

    m_notesHeading = new QLabel(core::L(QStringLiteral("inspector.notes")).toUpper(), m_notesSection);
    m_notesHeading->setFont(headingFont);
    m_notesHeading->setForegroundRole(QPalette::PlaceholderText);
    m_notesList->setContentsMargins(0, 0, 0, 0);
    m_notesList->setSpacing(themeSpace(QStringLiteral("xs")));
    auto *notesLayout = new QVBoxLayout(m_notesSection);
    notesLayout->setContentsMargins(0, 0, 0, themeSpace(QStringLiteral("sm")));
    notesLayout->setSpacing(themeSpace(QStringLiteral("xs")));
    notesLayout->addWidget(m_notesHeading);
    notesLayout->addLayout(m_notesList);
    m_notesSection->setParent(lowerBody);
    m_notesSection->hide();

    m_leaveNoteLabel = new QLabel(core::L(QStringLiteral("inspector.leaveNoteRow")), m_leaveNoteRow);
    m_leaveNoteLabel->setFont(themeFont(QStringLiteral("sm")));
    m_leaveNoteLabel->setForegroundRole(QPalette::PlaceholderText);
    m_leaveNoteLabel->setWordWrap(true);
    m_leaveNote->setIconName(QStringLiteral("edit-file"));
    connect(m_leaveNote, &QPushButton::clicked, this, &DiffView::openNoteBox);
    auto *leaveNoteLayout = new QHBoxLayout(m_leaveNoteRow);
    leaveNoteLayout->setContentsMargins(0, 0, 0, 0);
    leaveNoteLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    leaveNoteLayout->addWidget(m_leaveNoteLabel, 1, Qt::AlignVCenter);
    leaveNoteLayout->addWidget(m_leaveNote, 0, Qt::AlignVCenter);
    m_leaveNoteRow->setParent(lowerBody);
    m_leaveNoteRow->hide();
    m_noteText->setPlaceholderText(core::L(QStringLiteral("notes.placeholder")));
    m_noteText->setAccessibleName(core::L(QStringLiteral("notes.boxName")));
    m_noteText->setClearButtonEnabled(true);
    m_noteText->installEventFilter(this);
    m_notePost->setEnabled(false);
    connect(m_noteText, &QLineEdit::textChanged, this, [this](const QString &text) { m_notePost->setEnabled(!text.trimmed().isEmpty()); });
    connect(m_noteText, &QLineEdit::returnPressed, this, &DiffView::postNote);
    connect(m_notePost, &QPushButton::clicked, this, &DiffView::postNote);
    auto *closeNote = new IconButton(QStringLiteral("close"), core::L(QStringLiteral("composer.closeNote")), m_noteBox);
    connect(closeNote, &QToolButton::clicked, this, &DiffView::closeNoteBox);
    auto *noteBoxLayout = new QHBoxLayout(m_noteBox);
    noteBoxLayout->setContentsMargins(0, 0, 0, 0);
    noteBoxLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    noteBoxLayout->addWidget(m_noteText, 1);
    noteBoxLayout->addWidget(m_notePost);
    noteBoxLayout->addWidget(closeNote, 0, Qt::AlignVCenter);
    m_noteBox->setParent(lowerBody);
    m_noteBox->hide();

    auto *detailsHeading = new QLabel(core::L(QStringLiteral("inspector.details")).toUpper(), lowerBody);
    detailsHeading->setFont(headingFont);
    detailsHeading->setForegroundRole(QPalette::PlaceholderText);
    lowerLayout->addWidget(detailsHeading);
    m_details->setContentsMargins(0, 0, 0, 0);
    m_details->setHorizontalSpacing(themeSpace(QStringLiteral("md")));
    m_details->setVerticalSpacing(themeSpace(QStringLiteral("xs")));
    const QStringList labels{core::L(QStringLiteral("inspector.detail.size")), core::L(QStringLiteral("inspector.detail.kind")),
                             core::L(QStringLiteral("inspector.detail.dimensions")), core::L(QStringLiteral("inspector.detail.stored")),
                             core::L(QStringLiteral("inspector.detail.fmodEvents")), core::L(QStringLiteral("inspector.detail.fmodInside")),
                             core::L(QStringLiteral("inspector.detail.id"))};
    for (int row = 0; row < labels.size(); ++row) {
        auto *label = new QLabel(labels.at(row), lowerBody);
        label->setFont(themeFont(QStringLiteral("sm")));
        label->setForegroundRole(QPalette::PlaceholderText);
        auto *value = new QLabel(lowerBody);
        value->setWordWrap(true);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_details->addWidget(label, row, 0, Qt::AlignLeft | Qt::AlignTop);
        m_detailLabels.append(label);
        m_detailValues.append(value);
        if (row + 1 < labels.size()) {
            m_details->addWidget(value, row, 1);
            continue;
        }
        // The Id row: Git's own id in the fixed-width face, with a button that copies it.
        value->setFont(themeMonoFont(QStringLiteral("sm")));
        value->setWordWrap(false);
        m_copyId = new IconButton(QStringLiteral("copy"), core::L(QStringLiteral("inspector.detail.copyId")), lowerBody);
        connect(m_copyId, &QToolButton::clicked, this, [this] { QGuiApplication::clipboard()->setText(m_diff.objectId); });
        auto *idRow = new QHBoxLayout;
        idRow->setContentsMargins(0, 0, 0, 0);
        idRow->setSpacing(themeSpace(QStringLiteral("xs")));
        idRow->addWidget(value);
        idRow->addWidget(m_copyId);
        idRow->addStretch();
        m_details->addLayout(idRow, row, 1);
        m_details->setAlignment(label, Qt::AlignLeft | Qt::AlignVCenter);
    }
    m_details->setColumnStretch(1, 1);
    lowerLayout->addLayout(m_details);
    m_extraSlot->setContentsMargins(0, 0, 0, 0);
    lowerLayout->addLayout(m_extraSlot);
    lowerLayout->addWidget(m_versions);
    lowerLayout->addWidget(m_notesSection);
    lowerLayout->addWidget(m_leaveNoteRow);
    lowerLayout->addWidget(m_noteBox);
    lowerLayout->addStretch();
    lowerBody->setAutoFillBackground(false);
    m_lower->setWidget(lowerBody);
    m_lower->setWidgetResizable(true);
    m_lower->setFrameShape(QFrame::NoFrame);
    m_lower->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_lower->viewport()->setAutoFillBackground(false);
    m_lower->hide();

    m_split->addWidget(viewer);
    m_split->addWidget(m_lower);
    m_split->setChildrenCollapsible(false);
    m_split->setStretchFactor(0, 1);
    m_split->setStretchFactor(1, 0);
    if (m_settings && !m_settings->inspectorSplit().isEmpty())
        m_splitMoved = m_split->restoreState(m_settings->inspectorSplit());
    connect(m_split, &QSplitter::splitterMoved, this, [this] {
        m_splitMoved = true;
        if (m_settings)
            m_settings->setInspectorSplit(m_split->saveState());
    });

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_header);
    layout->addWidget(m_split, 1);

    connect(&Theme::instance(), &Theme::changed, this, [this] { setPath(m_path); });
    showEmpty();
}

void DiffView::setNotesSource(const core::RepositoryState *state)
{
    if (m_notesSource)
        disconnect(m_notesSource, nullptr, this, nullptr);
    m_notesSource = state;
    if (state)
        connect(state, &core::RepositoryState::fileNotesChanged, this, &DiffView::updateNotes);
    updateNotes();
}

void DiffView::setNotesScope(std::function<QList<core::Note>(const QString &path)> notesFor)
{
    m_notesFor = std::move(notesFor);
    updateNotes();
}

void DiffView::setHoldsNotes(bool hold)
{
    m_holdsNotes = hold;
    m_notesHeading->setText(core::L(hold ? QStringLiteral("inspector.notesNextSave") : QStringLiteral("inspector.notes")).toUpper());
    m_leaveNoteLabel->setText(core::L(hold ? QStringLiteral("inspector.leaveNoteRowNextSave") : QStringLiteral("inspector.leaveNoteRow")));
    updateNotes();
}

void DiffView::updateNotes()
{
    QList<core::Note> notes;
    if (m_notesSource && !m_path.isEmpty())
        notes = m_notesFor ? m_notesFor(m_path) : m_notesSource->notesAbout(m_path);
    m_notesSection->setVisible(!notes.isEmpty() && m_hasDiff);
    const bool canLeave = m_hasDiff && m_backend && (m_holdsNotes || (m_noteTarget && !m_noteTarget().id.isEmpty()));
    m_leaveNoteRow->setVisible(canLeave);
    m_noteBox->setVisible(canLeave && m_noteOpen);
    while (QLayoutItem *item = m_notesList->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const QColor accent = themeColor(QStringLiteral("color.state.note"));
    for (const core::Note &note : notes.mid(std::max<qsizetype>(0, notes.size() - kMaxInspectorNotes))) {
        if (!m_holdsNotes) {
            m_notesList->addWidget(new NoteCardView(note, QString(), accent, m_notesSection));
            continue;
        }
        auto *row = new QWidget(m_notesSection);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(themeSpace(QStringLiteral("xs")));
        rowLayout->addWidget(new NoteCardView(note, QString(), accent, row), 1);
        auto *change = new IconButton(QStringLiteral("edit-file"), core::L(QStringLiteral("inspector.editWaitingNote")), row);
        auto *remove = new IconButton(QStringLiteral("discard"), core::L(QStringLiteral("inspector.removeWaitingNote")), row);
        connect(change, &QToolButton::clicked, this, [this, note] { editHeldNote(note); });
        connect(remove, &QToolButton::clicked, this, [this, note] { removeHeldNote(note); });
        rowLayout->addWidget(change, 0, Qt::AlignTop);
        rowLayout->addWidget(remove, 0, Qt::AlignTop);
        m_notesList->addWidget(row);
    }
    fitLower();
}

void DiffView::setFileSource(std::function<QStringList()> firstFiles, std::function<QStringList()> allFiles)
{
    m_noteRefs->setSource(std::move(firstFiles), std::move(allFiles));
}

void DiffView::openNoteBox()
{
    m_noteOpen = true;
    m_leaveNote->hide();
    m_noteBox->show();
    m_noteText->setFocus();
    fitLower();
}

void DiffView::editHeldNote(const core::Note &note)
{
    m_editingHeld = note;
    m_noteRefs->setStoredText(note.text);
    m_notePost->setText(core::L(QStringLiteral("notes.saveEdit")));
    openNoteBox();
}

void DiffView::removeHeldNote(const core::Note &note)
{
    if (!m_backend)
        return;
    QMessageBox box(QMessageBox::Question, core::L(QStringLiteral("notes.deleteQuestion")),
                    core::L(QStringLiteral("notes.removeWaitingBody")), QMessageBox::NoButton, this);
    QPushButton *remove = box.addButton(core::L(QStringLiteral("notes.deleteConfirm")), QMessageBox::DestructiveRole);
    QPushButton *keep = box.addButton(core::L(QStringLiteral("notes.deleteKeep")), QMessageBox::RejectRole);
    box.setDefaultButton(keep);
    box.exec();
    if (box.clickedButton() != remove)
        return;
    whenSucceeded(this, m_backend->changeHeldNote(note, std::nullopt), [] {});
}

void DiffView::closeNoteBox()
{
    const bool editing = m_editingHeld.has_value();
    m_editingHeld.reset();
    m_notePost->setText(core::L(QStringLiteral("notes.post")));
    const bool draft = !editing && !m_noteText->text().trimmed().isEmpty();
    if (!draft) {
        m_noteText->clear();
        m_noteRefs->clear();
    }
    m_leaveNote->setText(core::L(draft ? QStringLiteral("composer.editNoteDraft") : QStringLiteral("composer.leaveNote")));
    const bool hadFocus = m_noteBox->isAncestorOf(QApplication::focusWidget());
    m_noteOpen = false;
    m_noteBox->hide();
    m_leaveNote->show();
    if (hadFocus)
        m_leaveNote->setFocus();
}

void DiffView::postNote()
{
    const QString text = m_noteRefs->storedText();
    const core::Snapshot target = m_noteTarget ? m_noteTarget() : core::Snapshot();
    if (text.isEmpty() || (!m_holdsNotes && target.id.isEmpty()) || !m_backend || m_path.isEmpty())
        return;
    m_notePost->setEnabled(false);
    QPointer<DiffView> self(this);
    core::GitOperation *operation = m_editingHeld ? m_backend->changeHeldNote(*m_editingHeld, text)
                                  : m_holdsNotes ? m_backend->holdFileNote(m_path, text)
                                                 : m_backend->addNote(target, m_path, text);
    whenSucceeded(this, operation, [self] {
        if (!self)
            return;
        self->m_noteText->clear();
        self->m_noteRefs->clear();
        self->closeNoteBox();
    });
}

bool DiffView::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_noteText && event->type() == QEvent::KeyPress
        && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
        closeNoteBox();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void DiffView::setPath(const QString &repoRelativePath)
{
    m_fmodWaiting = false;
    if (repoRelativePath != m_path) {
        m_noteText->clear();
        closeNoteBox();
    }
    m_path = repoRelativePath;
    setTourValue(this, repoRelativePath); // the file the tutorial asks to open
    if (repoRelativePath.isEmpty()) {
        m_header->hide();
        return;
    }
    m_storage = Storage::Unknown;
    const QString name = repoRelativePath.section(QLatin1Char('/'), -1);
    const QString ending = core::fileEnding(name);
    const QString base = ending.isEmpty() ? name : name.left(name.size() - ending.size() - 1);
    const QString muted = themeColor(QStringLiteral("color.text.muted")).name();
    m_name->setText(ending.isEmpty() ? name.toHtmlEscaped()
                                     : QStringLiteral("%1<span style=\"color:%2; font-weight:normal\">.%3</span>")
                                           .arg(base.toHtmlEscaped(), muted, name.mid(base.size() + 1).toHtmlEscaped()));
    m_name->setToolTip(core::PathUtils::displayPath(repoRelativePath));
    const QString folder = repoRelativePath.contains(QLatin1Char('/')) ? repoRelativePath.section(QLatin1Char('/'), 0, -2) : QString();
    m_where->setText(folder.isEmpty() ? core::L(QStringLiteral("inspector.projectFolder")) : core::PathUtils::shortPath(folder));
    m_where->setToolTip(core::PathUtils::displayPath(repoRelativePath));
    m_stateIcon->clear();
    m_stateIcon->hide();
    m_header->show();
}

void DiffView::setProjectFolder(std::function<QString()> root, const platform::IPlatform *platform)
{
    m_root = std::move(root);
    m_platform = platform;
}

void DiffView::setStorage(Storage storage)
{
    m_storage = storage;
    if (m_hasDiff)
        updateDetails();
}

void DiffView::setDetailsExtra(QWidget *widget)
{
    if (m_extra == widget)
        return;
    if (m_extra)
        m_extraSlot->removeWidget(m_extra);
    m_extra = widget;
    if (widget)
        m_extraSlot->addWidget(widget);
}

void DiffView::setFileVersions(core::IGitBackend *backend)
{
    m_backend = backend;
    if (!backend)
        m_versions->hide();
}

void DiffView::setPoppedOut(bool poppedOut)
{
    m_popOutButton->setVisible(!poppedOut);
    m_closeButton->setVisible(!poppedOut);
}

void DiffView::showNotice(const QString &iconName, const QString &title, const QString &details)
{
    m_fmodWaiting = false;
    m_spinnerDelay->stop();
    m_skeleton->stop();
    m_folderGrid->hide();
    if (iconName.isEmpty()) {
        m_messageIcon->clear();
        m_messageIcon->hide();
    } else {
        m_messageIcon->setPixmap(themeIconPixmap(iconName, 32, QStringLiteral("color.text.muted")));
        m_messageIcon->show();
    }
    m_messageTitle->setText(title);
    m_messageDetails->setText(details);
    m_messageDetails->setVisible(!details.isEmpty());
    m_caption->hide();
    m_toolbar->hide();
    m_zoom->hide();
    releaseMedia(m_messagePage);
    m_stack->setCurrentWidget(m_messagePage);
}

void DiffView::showEmpty()
{
    m_hasDiff = false;
    m_historyPath.clear();
    setPath({});
    m_lower->hide();
    showNotice(QStringLiteral("eye"), core::L(QStringLiteral("inspector.emptyTitle")), core::L(QStringLiteral("inspector.emptyBody")));
}

void DiffView::showFolder(const QString &repoRelativePath, int changedInside, const QStringList &filesInside,
                          bool countsEveryFile)
{
    m_hasDiff = false;
    setPath({});
    m_lower->hide();
    const QString name = repoRelativePath.section(QLatin1Char('/'), -1);
    showNotice(QStringLiteral("folder"), name.isEmpty() ? core::PathUtils::displayPath(repoRelativePath) : name,
               countsEveryFile ? core::Ln(QStringLiteral("inspector.folderFilesBody"), changedInside)
                               : core::Ln(QStringLiteral("inspector.folderBody"), changedInside));

    const QString root = m_root ? m_root() : QString();
    QList<std::pair<QString, qint64>> sized;
    if (!root.isEmpty()) {
        for (const QString &path : filesInside.mid(0, kFolderGridMaxFilesLooked)) {
            const QFileInfo info(core::PathUtils::absolutePath(root, path));
            if (info.isFile())
                sized.append({info.absoluteFilePath(), info.size()});
        }
    }
    m_folderPictures = core::largestWithThumbnails(sized, kFolderGridColumns * kFolderGridRows);
    m_folderGrid->setVisible(!m_folderPictures.isEmpty());
    fillFolderGrid();
}

void DiffView::fillFolderGrid()
{
    const int tile = Theme::instance().size(QStringLiteral("thumb.card"), 96);
    const qreal ratio = devicePixelRatioF();
    for (int i = 0; i < m_folderTiles.size(); ++i) {
        QLabel *cell = m_folderTiles.at(i);
        cell->setVisible(i < m_folderPictures.size());
        if (i >= m_folderPictures.size())
            continue;
        const QString &path = m_folderPictures.at(i);
        QPixmap picture = ThumbnailService::instance().thumbnail(path, int(tile * ratio));
        if (picture.isNull()) {
            picture = Icons::instance().pixmap(fileKindIcon(path), tile / 3, kindColorToken(fileKindIcon(path)));
        } else {
            picture = picture.scaled(QSize(tile, tile) * ratio, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            picture.setDevicePixelRatio(ratio);
        }
        cell->setPixmap(picture);
        cell->setToolTip(QFileInfo(path).fileName());
        cell->setAccessibleName(QFileInfo(path).fileName());
    }
}

void DiffView::showFmodProject(const QString &metadataFolder)
{
    m_hasDiff = false;
    setPath({});
    m_fmodFolder = metadataFolder;
    const QString project = metadataFolder.section(QLatin1Char('/'), 0, -2);
    m_name->setText(core::L(QStringLiteral("files.fmodProject")).toHtmlEscaped());
    m_name->setToolTip(core::PathUtils::displayPath(metadataFolder));
    m_where->setText(project.isEmpty() ? core::L(QStringLiteral("inspector.projectFolder")) : core::PathUtils::shortPath(project));
    m_where->setToolTip(core::PathUtils::displayPath(metadataFolder));
    m_header->show();
    showLoading();
}

void DiffView::showFmodChanges(const core::FmodFiles &files, const QStringList &changedFiles, core::IGitBackend *backend)
{
    // The skeleton stays until the list is compared (fmodView() shows it then).
    m_fmodWaiting = true;
    const QString root = m_root ? m_root() : QString();
    const QString project = m_fmodFolder.section(QLatin1Char('/'), 0, -2);
    fmodView()->setPlayback(backend, project);
    fmodView()->showFiles(files, root.isEmpty() ? QString() : core::PathUtils::absolutePath(root, project), changedFiles);
}

void DiffView::showMessage(const QString &title, const QString &details)
{
    m_hasDiff = false;
    m_lower->hide();
    showNotice({}, title, details);
}

void DiffView::showLoading()
{
    m_hasDiff = false;
    m_lower->hide();
    showNotice({}, {}, {});
    m_skeleton->start(core::L(QStringLiteral("preview.loadingPreviewMore")));
    m_spinnerDelay->start();
}

void DiffView::showFailed(const QString &title, const QString &message, const QString &code)
{
    m_spinnerDelay->stop();
    m_hasDiff = false;
    m_lower->hide();
    m_toolbar->hide();
    m_caption->hide();
    m_zoom->hide();
    QString note = core::L(QStringLiteral("inspector.failedNote"));
    if (!code.isEmpty())
        note += QStringLiteral("  ") + code;
    const QString said = message.isEmpty() ? title : title + QLatin1Char('\n') + message;
    m_card->showFile(fileKindIcon(m_path), core::kindName(m_path), said, note, !fileOnDisk().isEmpty());
    releaseMedia(m_card);
    m_stack->setCurrentWidget(m_card);
}

void DiffView::showDiff(const core::FileDiff &diff)
{
    m_screenDiff = diff;
    presentDiff(diff);
    resetVersions();
}

void DiffView::resetVersions()
{
    ++m_versionRequest;
    m_versionActions->hide();
    if (!m_backend || m_path.isEmpty()) {
        m_versions->hide();
        return;
    }
    QString iconName;
    QString status;
    if (!m_screenDiff.asFile) {
        switch (m_screenDiff.file.kind) {
        case core::ChangeKind::New:
            iconName = QStringLiteral("file-new");
            status = core::L(QStringLiteral("inspector.versions.statusNew"));
            break;
        case core::ChangeKind::Modified:
        case core::ChangeKind::Renamed:
            iconName = QStringLiteral("file-edited");
            status = core::L(QStringLiteral("inspector.versions.statusChanged"));
            break;
        case core::ChangeKind::Deleted:
            iconName = QStringLiteral("file-deleted");
            status = core::L(QStringLiteral("inspector.versions.statusDeleted"));
            break;
        case core::ChangeKind::Conflicted:
            iconName = QStringLiteral("conflict");
            status = core::L(QStringLiteral("inspector.versions.statusDeciding"));
            break;
        case core::ChangeKind::LeftOut:
            iconName = QStringLiteral("eye-off");
            status = core::L(QStringLiteral("inspector.versions.statusLeftOut"));
            break;
        }
    }
    m_versionStatusIcon->setVisible(!iconName.isEmpty());
    if (!iconName.isEmpty())
        m_versionStatusIcon->setPixmap(themeIconPixmap(iconName, 14, QStringLiteral("color.text.muted")));
    m_versionStatus->setText(status);
    m_versionStatus->setVisible(!status.isEmpty());
    m_versions->show();

    if (m_historyPath == m_path) {
        fillVersionPicker();
        return;
    }
    m_history.clear();
    m_historyPath = m_path;
    fillVersionPicker();
    const int request = m_versionRequest;
    const QPointer<DiffView> self(this);
    const QString path = m_path;
    onFinished(this, m_backend->loadFileHistory(path, [self, request, path](const QList<core::FileVersion> &history) {
        if (!self || request != self->m_versionRequest || path != self->m_path)
            return;
        self->m_history = history;
        self->fillVersionPicker();
        self->extractVersionPictures();
    }), {}, [](const core::UserFacingError &) {});
}

void DiffView::extractVersionPictures()
{
    const core::FileCategory category = core::categoryFor(m_path);
    if (!m_backend || (category != core::FileCategory::Picture && category != core::FileCategory::Video
                       && category != core::FileCategory::Model))
        return;
    const QPointer<DiffView> self(this);
    const QString path = m_path;
    for (const core::FileVersion &version : m_history.mid(0, kMaxVersionThumbnails)) {
        if (m_versionFiles.contains(version.snapshot.id + version.path))
            continue;
        const QString key = version.snapshot.id + version.path;
        m_versionFiles.insert(key, QString());
        onFinished(this, m_backend->extractFileVersion(version.snapshot, version.path, [self, key, path](const QString &file) {
            if (!self)
                return;
            self->m_versionFiles.insert(key, file);
            if (path == self->m_path)
                self->updateVersionIcons();
        }), {}, [](const core::UserFacingError &) {});
    }
}

void DiffView::updateVersionIcons()
{
    const int side = Theme::instance().size(QStringLiteral("thumb.rowWide"), 32);
    const int device = int(side * 1.5 * devicePixelRatioF());
    ThumbnailService &thumbnails = ThumbnailService::instance();
    const QString onDisk = fileOnDisk();
    for (int row = 0; row < m_versionPicker->count(); ++row) {
        const auto kind = FileVersionDelegate::RowKind(m_versionPicker->itemData(row, FileVersionDelegate::KindRole).toInt());
        QString file;
        if (kind == FileVersionDelegate::RowKind::Now) {
            file = onDisk;
        } else if (kind == FileVersionDelegate::RowKind::Version) {
            const int i = m_versionPicker->itemData(row, FileVersionDelegate::HistoryRole).toInt();
            if (i >= 0 && i < m_history.size())
                file = m_versionFiles.value(m_history.at(i).snapshot.id + m_history.at(i).path);
        }
        if (file.isEmpty())
            continue;
        if (const QPixmap picture = thumbnails.thumbnail(file, device); !picture.isNull())
            m_versionPicker->setItemIcon(row, QIcon(picture));
    }
}

void DiffView::fillVersionPicker()
{
    const QSignalBlocker quiet(m_versionPicker);
    m_versionPicker->clear();
    const bool changed = !m_screenDiff.asFile && m_screenDiff.file.kind != core::ChangeKind::Deleted;
    using Delegate = FileVersionDelegate;
    const auto addRow = [this](const QString &text, Delegate::RowKind kind, const QString &when) {
        m_versionPicker->addItem(text);
        const int row = m_versionPicker->count() - 1;
        m_versionPicker->setItemData(row, int(kind), Delegate::KindRole);
        m_versionPicker->setItemData(row, when, Delegate::WhenRole);
        return row;
    };
    const int nowRow = addRow(core::L(changed ? QStringLiteral("inspector.versions.nowUnsaved") : QStringLiteral("inspector.versions.now")),
                              Delegate::RowKind::Now, core::L(QStringLiteral("inspector.versions.nowWhen")));
    m_versionPicker->setItemData(nowRow, changed, Delegate::ChangedRole);
    m_versionPicker->setItemData(nowRow, int(m_screenDiff.file.kind), Delegate::ChangeRole);
    m_versionPicker->setItemData(nowRow, -1, Delegate::HistoryRole);
    const QDateTime now = QDateTime::currentDateTime();
    const QLocale locale;
    QString lastPerson;
    for (qsizetype i = 0; i < m_history.size(); ++i) {
        const core::Snapshot &snapshot = m_history.at(i).snapshot;
        const QString person = snapshot.authorEmail.isEmpty() ? snapshot.authorName : snapshot.authorEmail.toLower();
        if (person != lastPerson) {
            lastPerson = person;
            const int header = addRow(snapshot.authorName, Delegate::RowKind::Person, TimelineDelegate::friendlyTime(snapshot.when, now));
            m_versionPicker->setItemData(header, snapshot.authorEmail, Delegate::EmailRole);
            if (auto *items = qobject_cast<QStandardItemModel *>(m_versionPicker->model()))
                items->item(header)->setFlags(Qt::NoItemFlags);
        }
        core::ChangeKind change = core::ChangeKind::Modified;
        if (i + 1 < m_history.size() && m_history.at(i + 1).path != m_history.at(i).path)
            change = core::ChangeKind::Renamed;
        else if (i + 1 == m_history.size() && m_history.size() < kFileHistoryLimit)
            change = core::ChangeKind::New;
        const int row = addRow(core::SnapshotTags::shownTitle(snapshot.subject), Delegate::RowKind::Version,
                               locale.toString(snapshot.when, QLocale::ShortFormat));
        m_versionPicker->setItemData(row, int(change), Delegate::ChangeRole);
        m_versionPicker->setItemData(row, int(i), Delegate::HistoryRole);
        m_versionPicker->setItemData(row, core::L(QStringLiteral("inspector.versions.entry"),
                                                   {{QStringLiteral("title"), snapshot.subject},
                                                    {QStringLiteral("person"), snapshot.authorName},
                                                    {QStringLiteral("when"), TimelineDelegate::friendlyTime(snapshot.when, now)}}),
                                     Qt::ToolTipRole);
    }
    m_versionPicker->setCurrentIndex(0);
    updateVersionIcons();
    m_versionPicker->setVisible(!m_history.isEmpty());
    fitLower();
}

const core::FileVersion *DiffView::pickedVersion() const
{
    const int row = m_versionPicker->currentIndex();
    const QVariant stored = m_versionPicker->itemData(row, FileVersionDelegate::HistoryRole);
    const int index = stored.isValid() ? stored.toInt() : -1;
    return index >= 0 && index < m_history.size() ? &m_history.at(index) : nullptr;
}

void DiffView::pickVersion(int index)
{
    ++m_versionRequest;
    const core::FileVersion *version = index >= 0 ? pickedVersion() : nullptr;
    if (!version || !m_backend) {
        m_versionActions->hide();
        presentDiff(m_screenDiff);
        return;
    }
    const bool unsaved = !m_screenDiff.asFile && m_screenDiff.file.kind != core::ChangeKind::Deleted;
    m_bringBackVersion->setText(core::L(unsaved ? QStringLiteral("inspector.versions.bringBackKeepingUnsaved")
                                                : QStringLiteral("inspector.versions.bringBack")));
    m_versionActions->show();
    fitLower();
    const int request = m_versionRequest;
    const QPointer<DiffView> self(this);
    const QString title = version->snapshot.subject;
    const bool renamed = version->path != m_path;
    const core::FileChange file{m_path, renamed ? version->path : QString(), renamed ? core::ChangeKind::Renamed : core::ChangeKind::Modified};
    onFinished(this, m_backend->loadFileVersionDiff(version->snapshot, file,
                                                    [self, request, title](const core::FileDiff &loaded) {
        if (!self || request != self->m_versionRequest)
            return;
        core::FileDiff labelled = loaded;
        labelled.beforeLabel = core::L(QStringLiteral("inspector.versions.thenSide"), {{QStringLiteral("snapshot"), title}});
        labelled.afterLabel = core::L(QStringLiteral("inspector.versions.nowSide"));
        self->presentDiff(labelled);
    }, this), {}, [this, request](const core::UserFacingError &error) {
        if (error.isError() && request == m_versionRequest)
            showFailed(error.title(), error.message(), error.code);
    });
}

void DiffView::presentDiff(const core::FileDiff &diff)
{
    m_spinnerDelay->stop();
    m_skeleton->stop();
    m_diff = diff;
    m_hasDiff = true;
    if (!diff.asFile) {
        const auto [icon, word] = stateOf(diff.file.kind);
        if (!icon.isEmpty()) {
            m_stateIcon->setPixmap(themeIconPixmap(icon, 12, QStringLiteral("color.text.muted")));
            m_stateIcon->show();
            const QString folder = m_path.contains(QLatin1Char('/')) ? core::PathUtils::shortPath(m_path.section(QLatin1Char('/'), 0, -2))
                                                                     : core::L(QStringLiteral("inspector.projectFolder"));
            m_where->setText(folder + QStringLiteral(" · ") + word);
        }
    }
    const bool material = core::UnityMaterials::isMaterialPath(diff.file.path) && diff.kind == core::FileDiff::Kind::Text
        && (!diff.afterData.isEmpty() || !diff.beforeData.isEmpty());
    const bool shaderGraph = core::ShaderGraphs::isShaderGraphPath(diff.file.path) && diff.kind == core::FileDiff::Kind::Text
        && (!diff.afterData.isEmpty() || !diff.beforeData.isEmpty());
    m_canRender = material || shaderGraph || (core::isMarkdownPath(diff.file.path) && !diff.afterData.isEmpty() && diff.kind == core::FileDiff::Kind::Text);
    m_rendered = m_canRender && (m_settings ? m_settings->showsRendered(core::fileEnding(diff.file.path), true) : true);
    updateRenderToggle();
    showChosenView();
    updateDetails();
}

void DiffView::updateRenderToggle()
{
    // A Markdown page reads rendered or as its source; a Unity material shows on a ball or as text,
    // a Shader Graph as its graph or as text.
    const bool material = core::UnityMaterials::isMaterialPath(m_diff.file.path);
    const bool shaderGraph = core::ShaderGraphs::isShaderGraphPath(m_diff.file.path);
    if (shaderGraph) {
        m_renderedButton->setText(core::L(QStringLiteral("preview.shaderGraph")));
        m_renderedButton->setToolTip(core::L(QStringLiteral("preview.shaderGraphHint")));
        m_renderedButton->setIcon(themeIcon(QStringLiteral("shader-graph")));
        m_sourceButton->setText(core::L(QStringLiteral("preview.materialText")));
    } else {
        m_renderedButton->setText(core::L(material ? QStringLiteral("preview.materialBall") : QStringLiteral("preview.rendered")));
        m_renderedButton->setToolTip(core::L(material ? QStringLiteral("preview.materialBallHint") : QStringLiteral("preview.renderedHint")));
        m_renderedButton->setIcon(themeIcon(material ? QStringLiteral("file-3d") : QStringLiteral("markdown")));
        m_sourceButton->setText(core::L(material ? QStringLiteral("preview.materialText") : QStringLiteral("preview.source")));
    }
    m_renderedButton->setChecked(m_rendered);
    m_sourceButton->setChecked(!m_rendered);
    m_toolbar->setVisible(m_canRender);
}

void DiffView::showCard(const QString &note)
{
    const QString onDisk = fileOnDisk();
    m_card->showFile(fileKindIcon(m_diff.file.path), core::kindName(m_diff.file.path), sizeSummary(m_diff), note,
                     !onDisk.isEmpty());
    m_cardPicturePath.clear();
    const bool pastVersion = !m_diff.objectId.isEmpty() && !m_diff.objectIdIsLastSaved;
    if (m_diff.afterSize >= 0) {
        if (!pastVersion && m_backend)
            m_cardPicturePath = onDisk;
        else if (pastVersion && (m_backend || m_pictureSource) && core::mayHaveThumbnail(m_diff.file.path))
            loadCardVersion();
    }
    showCardPicture();
    releaseMedia(m_card);
    m_stack->setCurrentWidget(m_card);
    m_caption->hide();
    m_zoom->hide();
}

void DiffView::loadCardVersion()
{
    const QPointer<DiffView> self(this);
    const QString object = m_diff.objectId;
    core::IGitBackend *source = m_backend ? m_backend : m_pictureSource;
    onFinished(this, source->extractObject(object, QFileInfo(m_diff.file.path).suffix(), [self, object](const QString &file) {
        if (!self || file.isEmpty() || self->m_diff.objectId != object || self->m_stack->currentWidget() != self->m_card)
            return;
        self->m_cardPicturePath = file;
        self->showCardPicture();
    }), {}, [](const core::UserFacingError &) {});
}

void DiffView::showCardPicture()
{
    if (m_cardPicturePath.isEmpty())
        return;
    ThumbnailService &thumbnails = ThumbnailService::instance();
    m_card->setPicture(thumbnails.thumbnail(m_cardPicturePath, kCardPictureSide));
    if (!core::isUnrealAsset(m_diff.file.path))
        return;
    if (const QString kind = thumbnails.unrealKind(m_cardPicturePath); !kind.isEmpty())
        m_card->setKind(unrealKindIcon(kind), core::unrealKindName(kind));
}

void DiffView::showChosenView()
{
    const core::FileDiff &diff = m_diff;
    const bool labelled = !diff.beforeLabel.isEmpty();
    const QString before = labelled ? diff.beforeLabel : core::L(QStringLiteral("preview.before"));
    const QString after = labelled ? diff.afterLabel : core::L(QStringLiteral("preview.now"));
    m_caption->setText(core::L(QStringLiteral("preview.sideSide"), {{QStringLiteral("side"), diff.beforeLabel}, {QStringLiteral("side2"), diff.afterLabel}}));
    m_lower->show();
    using core::ViewerKind;
    switch (core::viewerFor(diff, m_rendered)) {
    case ViewerKind::Markdown:
        m_renderedView->setMarkdown(QString::fromUtf8(diff.afterData));
        releaseMedia(m_renderedView);
        m_stack->setCurrentWidget(m_renderedView);
        m_caption->hide();
        m_zoom->hide();
        return;
    case ViewerKind::TextDiff:
        m_text->showHunks(diff.hunks, diff.asFile, diff.file.path);
        releaseMedia(m_text);
        m_stack->setCurrentWidget(m_text);
        m_caption->setVisible(labelled);
        m_zoom->hide();
        return;
    case ViewerKind::ImageCompare:
        m_images->showImages(diff.beforeData, diff.beforeSize, diff.afterData, diff.afterSize, before, after);
        releaseMedia(m_images);
        m_stack->setCurrentWidget(m_images);
        m_caption->hide();
        updateZoomReadout();
        return;
    case ViewerKind::Video: {
        VideoCompareView *video = videoView();
        releaseMedia(video);
        video->showVideos(diff.beforeFile, diff.beforeSize, diff.afterFile, diff.afterSize, before, after);
        m_stack->setCurrentWidget(video);
        m_caption->hide();
        m_zoom->hide();
        return;
    }
    case ViewerKind::Audio: {
        AudioCompareView *audio = audioView();
        releaseMedia(audio);
        audio->showAudio(diff.beforeFile, diff.afterFile, before, after);
        m_stack->setCurrentWidget(audio);
        m_caption->hide();
        updateZoomReadout();
        return;
    }
    case ViewerKind::Midi: {
        MidiRollView *midi = midiView();
        releaseMedia(midi);
        midi->showMidi(diff.beforeFile, diff.afterFile, before, after);
        m_stack->setCurrentWidget(midi);
        m_caption->hide();
        updateZoomReadout();
        return;
    }
    case ViewerKind::Model3D: {
        ModelCompareView *model = modelView();
        releaseMedia(model);
        // A model in a Unity project wears the project's materials, found through its .meta file.
        const QString root = m_backend && m_backend->state() ? m_backend->state()->root() : QString();
        const QString inProject = root.isEmpty() ? QString() : QDir(root).filePath(diff.file.path);
        const bool unity = !inProject.isEmpty() && QFileInfo::exists(inProject + QStringLiteral(".meta"));
        model->setUnityProject(unity ? inProject : QString(), unityAssets().value(root));
        model->showModels(diff.beforeFile, diff.afterFile, before, after);
        if (unity) {
            QPointer<ModelCompareView> shown(model);
            readUnityAssets(this, root, [shown, inProject, root] {
                if (shown)
                    shown->setUnityProject(inProject, unityAssets().value(root));
            });
        }
        m_stack->setCurrentWidget(model);
        m_caption->hide();
        updateZoomReadout();
        return;
    }
    case ViewerKind::Material: {
        ModelCompareView *model = modelView();
        releaseMedia(model);
        const auto read = [](const QByteArray &text) -> std::optional<core::UnityMaterial> {
            if (text.isEmpty())
                return std::nullopt;
            const core::UnityMaterial material = core::UnityMaterials::parse(text);
            return material.ok ? std::optional(material) : std::nullopt;
        };
        const std::optional<core::UnityMaterial> was = read(diff.beforeData);
        const std::optional<core::UnityMaterial> now = read(diff.afterData);
        m_stack->setCurrentWidget(model);
        m_caption->hide();
        updateZoomReadout();
        // Textures and shaders are found by the ids in the project's .meta files, read once per
        // project in the background; the balls show their colours at once, and their pictures and
        // their shader's own colours when that is done.
        const QString root = m_backend && m_backend->state() ? m_backend->state()->root() : QString();
        const auto show = [was, now, before, after](ModelCompareView *view, const QHash<QString, QString> &assets) {
            const auto dressed = [&assets](std::optional<core::UnityMaterial> material) {
                if (material)
                    material = core::UnityMaterials::withShader(*material, core::UnityMaterials::readShader(material->shaderGuid, assets));
                return material;
            };
            view->showMaterials(dressed(was), dressed(now), assets, before, after);
        };
        show(model, unityAssets().value(root));
        QPointer<DiffView> self(this);
        QPointer<ModelCompareView> shown(model);
        const QString path = diff.file.path;
        readUnityAssets(this, root, [=] {
            if (self && shown && self->m_diff.file.path == path && self->m_stack->currentWidget() == shown)
                show(shown, unityAssets().value(root));
        });
        return;
    }
    case ViewerKind::ShaderGraph: {
        ShaderGraphView *graph = shaderGraphView();
        releaseMedia(graph);
        m_stack->setCurrentWidget(graph);
        m_caption->hide();
        // Texture names come from the project's .meta files, read once per project in the
        // background, as for materials; the graph shows at once and names its textures when done.
        const QString root = m_backend && m_backend->state() ? m_backend->state()->root() : QString();
        graph->setAssets(unityAssets().value(root));
        graph->showGraphs(diff.beforeData, diff.afterData);
        updateZoomReadout();
        QPointer<ShaderGraphView> shown(graph);
        readUnityAssets(this, root, [shown, root] {
            if (shown)
                shown->setAssets(unityAssets().value(root));
        });
        return;
    }
    case ViewerKind::Binary:
        showCard({});
        return;
    case ViewerKind::TooBig:
        showCard(core::L(QStringLiteral("inspector.tooBigNote")));
        return;
    case ViewerKind::Missing:
        showCard(core::L(QStringLiteral("inspector.deletedNote")));
        return;
    case ViewerKind::Message:
        break;
    }
    using Kind = core::FileDiff::Kind;
    switch (diff.kind) {
    case Kind::Text:
        showNotice({}, core::L(QStringLiteral("preview.fileEmpty")), {});
        break;
    case Kind::LineEndingsOnly:
        showNotice({}, core::L(QStringLiteral("preview.onlyInvisibleLineEndingsChanged")),
                   core::L(QStringLiteral("preview.textSameOftenHappensWhenFile")));
        break;
    case Kind::PermissionsOnly:
        showNotice({}, core::L(QStringLiteral("preview.onlyFilesPermissionsChanged")),
                   core::L(QStringLiteral("preview.contentSameOnlyWhetherRunProgram")));
        break;
    case Kind::RenameOnly:
        showNotice(QStringLiteral("file-renamed"), core::L(QStringLiteral("preview.renamedWithoutOtherChanges")),
                   core::L(QStringLiteral("preview.previouslyFile"), {{QStringLiteral("file"), core::PathUtils::displayPath(diff.file.originalPath)}}));
        break;
    case Kind::Conflicted:
        showNotice(QStringLiteral("conflict"), core::L(QStringLiteral("preview.bothSidesChangedFile")),
                   core::L(QStringLiteral("preview.chooseVersionKeepButtonsAbove")));
        break;
    default:
        showNotice({}, core::L(QStringLiteral("preview.nothingShow")), core::L(QStringLiteral("preview.fileHasNoVisibleChangesRight")));
        break;
    }
    m_lower->show();
}

void DiffView::updateDetails()
{
    updateNotes();
    const QString size = sizeSummary(m_diff);
    QString dimensions;
    if (m_diff.kind == core::FileDiff::Kind::Image) {
        const QSize before = pictureSize(m_diff.beforeData);
        const QSize after = pictureSize(m_diff.afterData);
        if (before.isValid() && after.isValid() && before != after)
            dimensions = core::L(QStringLiteral("inspector.dimensionsChanged"),
                                 {{QStringLiteral("before"), sizeWords(before)}, {QStringLiteral("after"), sizeWords(after)}});
        else if (after.isValid() || before.isValid())
            dimensions = sizeWords(after.isValid() ? after : before);
    }
    QString stored;
    if (m_storage == Storage::Separately)
        stored = core::L(QStringLiteral("inspector.storedSeparately"));
    else if (m_storage == Storage::Normally)
        stored = core::L(QStringLiteral("inspector.storedNormally"));
    QString id;
    if (m_settings && m_settings->advancedMode() && !m_diff.objectId.isEmpty())
        id = m_diff.objectIdIsLastSaved
            ? core::L(QStringLiteral("inspector.detail.idLastSaved"), {{QStringLiteral("id"), m_diff.objectId.left(12)}})
            : m_diff.objectId.left(12);
    const QString events = m_fmodEventsPath == m_diff.file.path ? m_fmodEvents : QString();
    if (m_fmodEventsPath != m_diff.file.path)
        findFmodEvents();
    const QString inside = m_fmodEventsPath == m_diff.file.path ? m_fmodInside : QString();
    const QStringList values{size, core::kindName(m_diff.file.path), dimensions, stored, events, inside, id};
    if (!events.isEmpty())
        m_detailLabels.at(4)->setText(m_fmodLabel);
    for (int row = 0; row < values.size(); ++row) {
        m_detailValues.at(row)->setText(values.at(row));
        m_detailValues.at(row)->setVisible(!values.at(row).isEmpty());
        m_detailLabels.at(row)->setVisible(!values.at(row).isEmpty());
    }
    m_copyId->setVisible(!id.isEmpty());
    m_detailValues.last()->setToolTip(m_diff.objectId);
    fitLower();
}

void DiffView::findFmodEvents()
{
    const QString path = m_diff.file.path;
    m_fmodEventsPath = path;
    m_fmodEvents.clear();
    m_fmodLabel.clear();
    m_fmodInside.clear();
    const QString root = m_root ? m_root() : QString();
    if (root.isEmpty() || path.isEmpty())
        return;
    const QString absolute = core::PathUtils::absolutePath(root, path);
    QPointer<DiffView> self(this);
    struct Found {
        QString label;
        QString value;
        QString metadataFolder;     ///< a built bank's project Metadata folder, repository-relative
        QString bankName;
    };
    auto *watcher = new QFutureWatcher<Found>(this);
    const bool changedHere = m_diff.file.kind != core::ChangeKind::LeftOut && m_fmodLoader;
    connect(watcher, &QFutureWatcher<Found>::finished, this, [self, watcher, path, changedHere] {
        watcher->deleteLater();
        if (!self || self->m_fmodEventsPath != path)
            return;
        const Found found = watcher->result();
        self->m_fmodLabel = found.label;
        self->m_fmodEvents = found.value;
        if (!self->m_fmodEvents.isEmpty() && self->m_hasDiff)
            self->updateDetails();
        if (found.bankName.isEmpty() || !changedHere)
            return;
        // What changed inside a built bank, read from its project on both sides of this change.
        self->m_fmodLoader(found.metadataFolder, [self, path, bank = found.bankName](const core::FmodFiles &files) {
            if (!self || self->m_fmodEventsPath != path)
                return;
            auto *compare = new QFutureWatcher<QString>(self);
            QObject::connect(compare, &QFutureWatcher<QString>::finished, self, [self, compare, path] {
                compare->deleteLater();
                if (!self || self->m_fmodEventsPath != path)
                    return;
                self->m_fmodInside = compare->result();
                if (self->m_hasDiff)
                    self->updateDetails();
            });
            compare->setFuture(QtConcurrent::run([files, bank] {
                const core::FmodProject before = core::FmodProjects::parse(files.before);
                const core::FmodProject now = core::FmodProjects::parse(files.now);
                const core::FmodBankChange change = core::FmodProjects::bankChanges(before, now, bank, core::FmodProjects::compare(before, now));
                if (!change.found)
                    return QString();
                if (change.isEmpty())
                    return core::L(QStringLiteral("inspector.fmodInside.same"));
                QStringList lines;
                const auto items = [](const QStringList &list) { return QVariantMap{{QStringLiteral("items"), list.join(QStringLiteral(", "))}}; };
                if (!change.added.isEmpty())
                    lines.append(core::L(QStringLiteral("inspector.fmodInside.added"), items(change.added)));
                if (!change.removed.isEmpty())
                    lines.append(core::L(QStringLiteral("inspector.fmodInside.removed"), items(change.removed)));
                if (!change.changed.isEmpty())
                    lines.append(core::L(QStringLiteral("inspector.fmodInside.changed"), items(change.changed)));
                if (!change.soundsChanged.isEmpty())
                    lines.append(core::L(QStringLiteral("inspector.fmodInside.sounds"), items(change.soundsChanged)));
                return lines.join(QLatin1Char('\n'));
            }));
        });
    });
    // The project as it is on disk names the events, also for a file shown from a snapshot.
    watcher->setFuture(QtConcurrent::run([absolute, root] {
        Found found;
        if (!core::FmodProjects::bankNameOfFile(QFileInfo(absolute).fileName()).isEmpty()) {
            const core::FmodBuiltBank bank = core::FmodProjects::builtBankOnDisk(absolute, root);
            if (bank.bankPath.isEmpty())
                return found;
            found.label = core::L(QStringLiteral("inspector.detail.fmodBank"));
            found.value = core::Ln(QStringLiteral("inspector.fmodBankHolds"), int(bank.events.size()), {{QStringLiteral("bank"), bank.bankPath}});
            found.metadataFolder = QDir(root).relativeFilePath(bank.projectFolder + QStringLiteral("/Metadata"));
            found.bankName = core::FmodProjects::bankNameOfFile(QFileInfo(absolute).fileName());
            if (QFileInfo(absolute).fileName().endsWith(QLatin1StringView(".strings.bank"), Qt::CaseInsensitive))
                found.bankName = bank.bankPath.section(QLatin1Char('/'), -1);
            return found;
        }
        const auto asset = core::FmodProjects::assetOnDisk(absolute);
        if (asset.first.isEmpty())
            return found;
        found.label = core::L(QStringLiteral("inspector.detail.fmodEvents"));
        found.value = core::FmodProjects::eventsUsing(core::FmodProjects::readOnDisk(asset.first), asset.second).join(QLatin1Char('\n'));
        return found;
    }));
}

void DiffView::fitLower()
{
    if (m_splitMoved || !m_lower->isVisible() || !m_lower->widget())
        return;
    const int total = m_split->height();
    if (total <= 0)
        return;
    const int wanted = std::min(m_lower->widget()->sizeHint().height() + 2, int(total * kLowerShare));
    m_split->setSizes({total - wanted, wanted});
}

qreal DiffView::viewerZoom() const
{
    if (m_stack->currentWidget() == m_images)
        return m_images->currentZoom();
    if (m_model && m_stack->currentWidget() == m_model)
        return m_model->currentZoom();
    if (m_shaderGraph && m_stack->currentWidget() == m_shaderGraph)
        return m_shaderGraph->currentZoom();
    if (m_audio && m_stack->currentWidget() == m_audio)
        return m_audio->currentZoom();
    if (m_midi && m_stack->currentWidget() == m_midi)
        return m_midi->currentZoom();
    return 0;
}

void DiffView::setViewerZoom(qreal zoom)
{
    if (m_model && m_stack->currentWidget() == m_model)
        m_model->setZoom(zoom);
    else if (m_shaderGraph && m_stack->currentWidget() == m_shaderGraph)
        m_shaderGraph->setZoom(zoom);
    else if (m_audio && m_stack->currentWidget() == m_audio)
        m_audio->setZoom(zoom);
    else if (m_midi && m_stack->currentWidget() == m_midi)
        m_midi->setZoom(zoom);
    else
        m_images->setZoom(zoom);
}

void DiffView::updateZoomReadout()
{
    const qreal zoom = viewerZoom();
    const bool shown = m_hasDiff && zoom > 0;
    const bool onModel = m_model && m_stack->currentWidget() == m_model;
    const bool onGraph = m_shaderGraph && m_stack->currentWidget() == m_shaderGraph;
    const bool onAudio = m_audio && m_stack->currentWidget() == m_audio;
    const bool onMidi = m_midi && m_stack->currentWidget() == m_midi;
    if (shown && onModel)
        m_model->setZoomControls(m_zoom);
    else if (shown && onGraph)
        m_shaderGraph->setZoomControls(m_zoom);
    else if (shown && onAudio)
        m_audio->setZoomControls(m_zoom);
    else if (shown && onMidi)
        m_midi->setZoomControls(m_zoom);
    else if (shown)
        m_images->setZoomControls(m_zoom);
    m_zoom->setVisible(shown);
    // A sound or a song fits while all of it shows; zoom 1 there is the whole length, not life size.
    const bool fitting = onAudio || onMidi ? zoom <= 1 : !onModel && !onGraph && m_images->isFitting();
    if (shown)
        m_zoom->setZoom(zoom, fitting);
}

void DiffView::releaseMedia(QWidget *next)
{
    if (m_video && next != m_video)
        m_video->stop();
    if (m_audio && next != m_audio)
        m_audio->stop();
    if (m_midi && next != m_midi)
        m_midi->stop();
    if (m_model && next != m_model)
        m_model->clear();
}

QString DiffView::fileOnDisk() const
{
    const QString root = m_root ? m_root() : QString();
    if (root.isEmpty() || m_path.isEmpty())
        return {};
    const QString absolute = core::PathUtils::absolutePath(root, m_path);
    return QFileInfo::exists(absolute) ? absolute : QString();
}

void DiffView::popOut()
{
    if (!m_hasDiff)
        return;
    auto *window = new QMainWindow(this, Qt::Window);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setWindowTitle(core::L(QStringLiteral("inspector.windowTitle"),
                                   {{QStringLiteral("file"), m_path.section(QLatin1Char('/'), -1)}}));
    window->setAutoFillBackground(true);
    auto *body = new QWidget(window);
    window->setCentralWidget(body);
    if (m_platform && m_platform->usesCustomTitleBar()) {
        auto *title = new QLabel(window->windowTitle(), window->menuBar());
        title->setFont(themeFont(QStringLiteral("sm")));
        title->setContentsMargins(themeSpace(QStringLiteral("md")), 0, 0, 0);
        title->setAttribute(Qt::WA_TransparentForMouseEvents);
        window->menuBar()->setCornerWidget(title, Qt::TopLeftCorner);
        WindowFrame::install(window, *m_platform);
    }
    auto *viewer = new DiffView(m_settings, body);
    viewer->setPoppedOut(true);
    viewer->setProjectFolder(m_root, m_platform);
    viewer->setPath(m_path);
    viewer->setStorage(m_storage);
    viewer->showDiff(m_diff);
    auto *layout = new QVBoxLayout(body);
    const int margin = themeSpace(QStringLiteral("md"));
    layout->setContentsMargins(margin, margin, margin, margin);
    layout->addWidget(viewer);
    const QRect available = (screen() ? screen() : QGuiApplication::primaryScreen())->availableGeometry();
    const QSize size = (QSizeF(available.size()) * kPopOutShare).toSize();
    window->setGeometry(QRect(available.center() - QPoint(size.width() / 2, size.height() / 2), size));
    window->show();
}

AudioCompareView *DiffView::audioView()
{
    if (!m_audio) {
        m_audio = new AudioCompareView(m_stack);
        m_stack->addWidget(m_audio);
        connect(m_audio, &AudioCompareView::zoomChanged, this, &DiffView::updateZoomReadout);
    }
    return m_audio;
}

MidiRollView *DiffView::midiView()
{
    if (!m_midi) {
        m_midi = new MidiRollView(m_stack);
        m_stack->addWidget(m_midi);
        connect(m_midi, &MidiRollView::zoomChanged, this, &DiffView::updateZoomReadout);
    }
    return m_midi;
}

VideoCompareView *DiffView::videoView()
{
    if (!m_video) {
        m_video = new VideoCompareView(m_stack);
        m_stack->addWidget(m_video);
    }
    return m_video;
}

FmodChangesView *DiffView::fmodView()
{
    if (!m_fmod) {
        m_fmod = new FmodChangesView(m_stack);
        m_stack->addWidget(m_fmod);
        connect(m_fmod, &FmodChangesView::shown, this, [this] {
            if (!m_fmodWaiting)
                return; // another file or folder was chosen meanwhile
            m_fmodWaiting = false;
            m_spinnerDelay->stop();
            m_skeleton->stop();
            m_folderGrid->hide();
            m_lower->hide();
            m_caption->hide();
            m_toolbar->hide();
            m_zoom->hide();
            releaseMedia(m_fmod);
            m_stack->setCurrentWidget(m_fmod);
        });
    }
    return m_fmod;
}

ShaderGraphView *DiffView::shaderGraphView()
{
    if (!m_shaderGraph) {
        m_shaderGraph = new ShaderGraphView(m_stack);
        m_stack->addWidget(m_shaderGraph);
        connect(m_shaderGraph, &ShaderGraphView::zoomChanged, this, &DiffView::updateZoomReadout);
    }
    return m_shaderGraph;
}

ModelCompareView *DiffView::modelView()
{
    if (!m_model) {
        m_model = new ModelCompareView(m_stack);
        m_stack->addWidget(m_model);
        connect(m_model, &ModelCompareView::zoomChanged, this, &DiffView::updateZoomReadout);
    }
    return m_model;
}

} // namespace gitease::ui
