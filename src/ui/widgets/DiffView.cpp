#include "ui/widgets/DiffView.h"

#include "app/settings/AppSettings.h"
#include "core/service/IGitBackend.h"
#include "core/fs/PathUtils.h"
#include "core/i18n/Localization.h"
#include "core/parsing/DiffParser.h"
#include "core/preview/FileKinds.h"
#include "platform/IPlatform.h"
#include "ui/components/Buttons.h"
#include "ui/components/Feedback.h"
#include "ui/OperationFeedback.h"
#include "ui/preview/ThumbnailService.h"
#include "ui/shell/Shortcuts.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/BinaryCard.h"
#include "ui/widgets/ImageCompareView.h"
#include "ui/widgets/ModelCompareView.h"
#include "ui/widgets/TextDiffView.h"
#include "ui/widgets/TimelineDelegate.h"
#include "ui/widgets/VideoCompareView.h"

#include <QBuffer>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QMessageBox>
#include <QDesktopServices>
#include <QFileInfo>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QLocale>
#include <QMenu>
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

namespace gitease::ui {
namespace {

/// How long a load may take before the spinner appears, so a fast one never flashes (docs/ui/06 §3).
constexpr int kSpinnerDelayMs = 150;
/// The most of the Inspector's height the versions and details take by themselves.
constexpr qreal kLowerShare = 0.45;
/// The thumbnail asked for the binary card, in device pixels: its 96-pixel picture at twice the density.
constexpr int kCardPictureSide = 192;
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
    }
    return {};
}

} // namespace

DiffView::DiffView(app::AppSettings *settings, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
    , m_header(new QWidget(this))
    , m_name(new QLabel(m_header))
    , m_stateIcon(new QLabel(m_header))
    , m_where(new QLabel(m_header))
    , m_zoomButton(new QToolButton(m_header))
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
    , m_spinner(new InlineSpinner(16, m_messagePage))
    , m_messageTitle(new QLabel(m_messagePage))
    , m_messageDetails(new QLabel(m_messagePage))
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
    QFont nameFont = themeFont(QStringLiteral("lg"));
    nameFont.setBold(true);
    m_name->setFont(nameFont);
    m_name->setTextFormat(Qt::RichText);
    m_name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_where->setFont(themeFont(QStringLiteral("sm")));
    m_where->setForegroundRole(QPalette::PlaceholderText);
    m_where->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    m_zoomButton->setAutoRaise(true);
    m_zoomButton->setFont(themeFont(QStringLiteral("sm")));
    m_zoomButton->setIcon(themeIcon(QStringLiteral("search"), QStringLiteral("color.text.muted")));
    m_zoomButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_zoomButton->setToolTip(Shortcuts::tip(core::L(QStringLiteral("inspector.zoomHint")), QStringLiteral("zoomFit")));
    m_zoomButton->setAccessibleName(core::L(QStringLiteral("inspector.zoomHint")));
    auto *zoomMenu = new QMenu(m_zoomButton);
    zoomMenu->addAction(core::L(QStringLiteral("inspector.zoomFit")), this, [this] { m_images->setZoom(0); });
    zoomMenu->addAction(core::L(QStringLiteral("inspector.zoom100")), this, [this] { m_images->setZoom(1); });
    zoomMenu->addAction(core::L(QStringLiteral("inspector.zoom200")), this, [this] { m_images->setZoom(2); });
    connect(m_zoomButton, &QToolButton::clicked, this, [this, zoomMenu] {
        zoomMenu->popup(m_zoomButton->mapToGlobal(QPoint(0, m_zoomButton->height())));
    });
    m_zoomButton->hide();
    connect(m_images, &ImageCompareView::zoomChanged, this, &DiffView::updateZoomReadout);
    Shortcuts::add(this, QStringLiteral("zoomFit"), Qt::WidgetWithChildrenShortcut, [this] { m_images->setZoom(0); });
    Shortcuts::add(this, QStringLiteral("zoomLifeSize"), Qt::WidgetWithChildrenShortcut, [this] { m_images->setZoom(1); });
    Shortcuts::add(this, QStringLiteral("zoomIn"), Qt::WidgetWithChildrenShortcut, [this] {
        if (const qreal zoom = m_images->currentZoom(); zoom > 0)
            m_images->setZoom(zoom * 1.25);
    });
    Shortcuts::add(this, QStringLiteral("zoomOut"), Qt::WidgetWithChildrenShortcut, [this] {
        if (const qreal zoom = m_images->currentZoom(); zoom > 0)
            m_images->setZoom(zoom / 1.25);
    });

    auto *moreMenu = new QMenu(m_moreButton);
    connect(moreMenu, &QMenu::aboutToShow, this, [this, moreMenu] {
        moreMenu->clear();
        const QString onDisk = fileOnDisk();
        QAction *open = moreMenu->addAction(themeIcon(QStringLiteral("external-link")), core::L(QStringLiteral("inspector.openMenu")),
                                            this, [onDisk] { QDesktopServices::openUrl(QUrl::fromLocalFile(onDisk)); });
        open->setEnabled(!onDisk.isEmpty());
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
    connect(m_closeButton, &QToolButton::clicked, this, [this] {
        showEmpty();
        emit closeRequested();
    });

    auto *nameRow = new QHBoxLayout;
    nameRow->setContentsMargins(0, 0, 0, 0);
    nameRow->setSpacing(themeSpace(QStringLiteral("xs")));
    nameRow->addWidget(m_name, 1);
    nameRow->addWidget(m_zoomButton);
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
    messageLayout->addWidget(m_spinner, 0, Qt::AlignHCenter);
    messageLayout->addWidget(m_messageTitle);
    messageLayout->addWidget(m_messageDetails);
    messageLayout->addStretch();
    messageLayout->setContentsMargins(themeSpace(QStringLiteral("xl")), themeSpace(QStringLiteral("lg")),
                                      themeSpace(QStringLiteral("xl")), themeSpace(QStringLiteral("lg")));
    m_spinner->hide();
    m_spinnerDelay->setSingleShot(true);
    m_spinnerDelay->setInterval(kSpinnerDelayMs);
    connect(m_spinnerDelay, &QTimer::timeout, this, [this] {
        m_spinner->show();
        m_messageTitle->setText(core::L(QStringLiteral("preview.loadingPreviewMore")));
    });

    m_renderedView->setOpenExternalLinks(true);
    m_renderedView->setFrameShape(QFrame::NoFrame);
    m_stack->addWidget(m_messagePage);
    m_stack->addWidget(m_text);
    m_stack->addWidget(m_images);
    m_stack->addWidget(m_renderedView);
    m_stack->addWidget(m_card);
    connect(&ThumbnailService::instance(), &ThumbnailService::ready, this, [this](const QString &path) {
        if (!m_cardPicturePath.isEmpty() && path == m_cardPicturePath && m_stack->currentWidget() == m_card)
            m_card->setPicture(ThumbnailService::instance().thumbnail(path, kCardPictureSide));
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
    lowerLayout->setContentsMargins(0, themeSpace(QStringLiteral("sm")), 0, 0);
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
    connect(m_versionPicker, &QComboBox::activated, this, &DiffView::pickVersion);
    m_bringBackVersion->setIconName(QStringLiteral("restore"));
    m_bringBackVersion->setToolTip(core::L(QStringLiteral("inspector.versions.bringBackTip")));
    m_bringBackCopy->setIconName(QStringLiteral("copy"));
    m_bringBackCopy->setToolTip(core::L(QStringLiteral("inspector.versions.copyTip")));
    connect(m_bringBackVersion, &QPushButton::clicked, this, [this] {
        const core::Snapshot *snapshot = pickedVersion();
        if (!snapshot || !m_backend)
            return;
        QMessageBox box(QMessageBox::Question, core::L(QStringLiteral("history.restoreFileQuestion")),
                        core::L(QStringLiteral("history.makeFileLookExactlyLikeDidQuestion"),
                                {{QStringLiteral("file"), core::PathUtils::displayPath(m_path)}, {QStringLiteral("snapshot"), snapshot->subject}}),
                        QMessageBox::Cancel, this);
        box.setInformativeText(core::L(QStringLiteral("history.giteaseSavesNewSnapshotNothingHistory")));
        QPushButton *restore = box.addButton(core::L(QStringLiteral("history.restoreFile")), QMessageBox::AcceptRole);
        box.setDefaultButton(restore);
        box.exec();
        if (box.clickedButton() == restore)
            whenSucceeded(this, m_backend->restoreFileFromSnapshot(*snapshot, m_path), [] {});
    });
    connect(m_bringBackCopy, &QPushButton::clicked, this, [this] {
        if (const core::Snapshot *snapshot = pickedVersion(); snapshot && m_backend)
            whenSucceeded(this, m_backend->restoreFileAsCopy(*snapshot, m_path), [] {});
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
    lowerLayout->addWidget(m_versions);

    auto *detailsHeading = new QLabel(core::L(QStringLiteral("inspector.details")).toUpper(), lowerBody);
    detailsHeading->setFont(headingFont);
    detailsHeading->setForegroundRole(QPalette::PlaceholderText);
    lowerLayout->addWidget(detailsHeading);
    m_details->setContentsMargins(0, 0, 0, 0);
    m_details->setHorizontalSpacing(themeSpace(QStringLiteral("md")));
    m_details->setVerticalSpacing(themeSpace(QStringLiteral("xs")));
    const QStringList labels{core::L(QStringLiteral("inspector.detail.size")), core::L(QStringLiteral("inspector.detail.kind")),
                             core::L(QStringLiteral("inspector.detail.dimensions")), core::L(QStringLiteral("inspector.detail.stored"))};
    for (int row = 0; row < labels.size(); ++row) {
        auto *label = new QLabel(labels.at(row), lowerBody);
        label->setFont(themeFont(QStringLiteral("sm")));
        label->setForegroundRole(QPalette::PlaceholderText);
        auto *value = new QLabel(lowerBody);
        value->setWordWrap(true);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_details->addWidget(label, row, 0, Qt::AlignLeft | Qt::AlignTop);
        m_details->addWidget(value, row, 1);
        m_detailLabels.append(label);
        m_detailValues.append(value);
    }
    m_details->setColumnStretch(1, 1);
    lowerLayout->addLayout(m_details);
    m_extraSlot->setContentsMargins(0, 0, 0, 0);
    lowerLayout->addLayout(m_extraSlot);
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

void DiffView::setPath(const QString &repoRelativePath)
{
    m_path = repoRelativePath;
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
    m_spinnerDelay->stop();
    m_spinner->hide();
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
    m_zoomButton->hide();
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

void DiffView::showFolder(const QString &repoRelativePath, int changedInside)
{
    m_hasDiff = false;
    setPath({});
    m_lower->hide();
    const QString name = repoRelativePath.section(QLatin1Char('/'), -1);
    showNotice(QStringLiteral("folder"), name.isEmpty() ? core::PathUtils::displayPath(repoRelativePath) : name,
               core::Ln(QStringLiteral("inspector.folderBody"), changedInside));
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
    m_spinnerDelay->start();
}

void DiffView::showFailed(const QString &title, const QString &message, const QString &code)
{
    m_spinnerDelay->stop();
    m_hasDiff = false;
    m_lower->hide();
    m_toolbar->hide();
    m_caption->hide();
    m_zoomButton->hide();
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
    onFinished(this, m_backend->loadFileHistory(path, [self, request, path](const QList<core::Snapshot> &history) {
        if (!self || request != self->m_versionRequest || path != self->m_path)
            return;
        self->m_history = history;
        self->fillVersionPicker();
    }), {}, [](const core::UserFacingError &) {});
}

void DiffView::fillVersionPicker()
{
    const QSignalBlocker quiet(m_versionPicker);
    m_versionPicker->clear();
    const bool changed = !m_screenDiff.asFile && m_screenDiff.file.kind != core::ChangeKind::Deleted;
    m_versionPicker->addItem(core::L(changed ? QStringLiteral("inspector.versions.nowUnsaved") : QStringLiteral("inspector.versions.now")));
    const QDateTime now = QDateTime::currentDateTime();
    for (const core::Snapshot &snapshot : std::as_const(m_history)) {
        m_versionPicker->addItem(core::L(QStringLiteral("inspector.versions.entry"),
                                         {{QStringLiteral("title"), snapshot.subject},
                                          {QStringLiteral("person"), snapshot.authorName},
                                          {QStringLiteral("when"), TimelineDelegate::friendlyTime(snapshot.when, now)}}));
    }
    m_versionPicker->setCurrentIndex(0);
    m_versionPicker->setVisible(!m_history.isEmpty());
    fitLower();
}

const core::Snapshot *DiffView::pickedVersion() const
{
    const int index = m_versionPicker->currentIndex() - 1;
    return index >= 0 && index < m_history.size() ? &m_history.at(index) : nullptr;
}

void DiffView::pickVersion(int index)
{
    ++m_versionRequest;
    const core::Snapshot *snapshot = index > 0 ? pickedVersion() : nullptr;
    if (!snapshot || !m_backend) {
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
    const QString title = snapshot->subject;
    onFinished(this, m_backend->loadFileVersionDiff(*snapshot, core::FileChange{m_path, {}, core::ChangeKind::Modified},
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
    if (isVisible())
        Motion::crossFade(m_stack, QStringLiteral("fast"));
    m_spinnerDelay->stop();
    m_spinner->hide();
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
    m_canRender = core::isMarkdownPath(diff.file.path) && !diff.afterData.isEmpty() && diff.kind == core::FileDiff::Kind::Text;
    m_rendered = m_canRender && (m_settings ? m_settings->showsRendered(core::fileEnding(diff.file.path), true) : true);
    updateRenderToggle();
    showChosenView();
    updateDetails();
}

void DiffView::updateRenderToggle()
{
    m_renderedButton->setChecked(m_rendered);
    m_sourceButton->setChecked(!m_rendered);
    m_toolbar->setVisible(m_canRender);
}

void DiffView::showCard(const QString &note)
{
    const QString onDisk = fileOnDisk();
    m_card->showFile(fileKindIcon(m_diff.file.path), core::kindName(m_diff.file.path), sizeSummary(m_diff), note,
                     !onDisk.isEmpty());
    m_cardPicturePath = m_backend && m_diff.afterSize >= 0 ? onDisk : QString();
    if (!m_cardPicturePath.isEmpty())
        m_card->setPicture(ThumbnailService::instance().thumbnail(m_cardPicturePath, kCardPictureSide));
    releaseMedia(m_card);
    m_stack->setCurrentWidget(m_card);
    m_caption->hide();
    m_zoomButton->hide();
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
        m_zoomButton->hide();
        return;
    case ViewerKind::TextDiff:
        m_text->showHunks(diff.hunks, diff.asFile);
        releaseMedia(m_text);
        m_stack->setCurrentWidget(m_text);
        m_caption->setVisible(labelled);
        m_zoomButton->hide();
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
        m_zoomButton->hide();
        return;
    }
    case ViewerKind::Model3D: {
        ModelCompareView *model = modelView();
        releaseMedia(model);
        model->showModels(diff.beforeFile, diff.afterFile, before, after);
        m_stack->setCurrentWidget(model);
        m_caption->hide();
        m_zoomButton->hide();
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
    const QStringList values{size, core::kindName(m_diff.file.path), dimensions, stored};
    for (int row = 0; row < values.size(); ++row) {
        m_detailValues.at(row)->setText(values.at(row));
        m_detailValues.at(row)->setVisible(!values.at(row).isEmpty());
        m_detailLabels.at(row)->setVisible(!values.at(row).isEmpty());
    }
    fitLower();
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

void DiffView::updateZoomReadout()
{
    const qreal zoom = m_images->currentZoom();
    const bool shown = m_hasDiff && m_stack->currentWidget() == m_images && zoom > 0;
    m_zoomButton->setVisible(shown);
    if (shown)
        m_zoomButton->setText(QLocale().toString(qRound(zoom * 100)) + QStringLiteral(" %"));
}

void DiffView::releaseMedia(QWidget *next)
{
    if (m_video && next != m_video)
        m_video->stop();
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
    auto *window = new QWidget(this, Qt::Window);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setWindowTitle(core::L(QStringLiteral("inspector.windowTitle"),
                                   {{QStringLiteral("file"), m_path.section(QLatin1Char('/'), -1)}}));
    window->setAutoFillBackground(true);
    auto *viewer = new DiffView(m_settings, window);
    viewer->setPoppedOut(true);
    viewer->setProjectFolder(m_root, m_platform);
    viewer->setPath(m_path);
    viewer->setStorage(m_storage);
    viewer->showDiff(m_diff);
    auto *layout = new QVBoxLayout(window);
    const int margin = themeSpace(QStringLiteral("md"));
    layout->setContentsMargins(margin, margin, margin, margin);
    layout->addWidget(viewer);
    const QRect available = (screen() ? screen() : QGuiApplication::primaryScreen())->availableGeometry();
    const QSize size = (QSizeF(available.size()) * kPopOutShare).toSize();
    window->setGeometry(QRect(available.center() - QPoint(size.width() / 2, size.height() / 2), size));
    window->show();
}

VideoCompareView *DiffView::videoView()
{
    if (!m_video) {
        m_video = new VideoCompareView(m_stack);
        m_stack->addWidget(m_video);
    }
    return m_video;
}

ModelCompareView *DiffView::modelView()
{
    if (!m_model) {
        m_model = new ModelCompareView(m_stack);
        m_stack->addWidget(m_model);
    }
    return m_model;
}

} // namespace gitease::ui
