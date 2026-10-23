#include "ui/components/FileListControls.h"

#include "app/settings/AppSettings.h"
#include "core/i18n/Localization.h"
#include "ui/components/Inputs.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/FileTileDelegate.h"
#include "ui/tutorial/TourAnchor.h"

#include <QActionGroup>
#include <QBoxLayout>
#include <QListView>
#include <QMenu>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QTreeView>

#include <algorithm>

namespace gitease::ui {
namespace {

/// The grid cards' smallest and biggest picture side, in logical pixels.
constexpr int kSmallestTile = 72;
constexpr int kBiggestTile = 320;

} // namespace

FileListControls::FileListControls(QTreeView *rows, QWidget *rowsFrame, core::FileTreeModel &model,
                                   app::AppSettings &settings, QWidget *parent)
    : QObject(parent)
    , m_rows(rows)
    , m_rowsFrame(rowsFrame)
    , m_model(model)
    , m_settings(settings)
    , m_groupBy(new QToolButton(parent))
    , m_view(new SegmentedToggle(parent))
    , m_tileSize(new QSlider(Qt::Horizontal, parent))
    , m_grid(new QListView(parent))
    , m_tiles(new FileTileDelegate(m_grid))
{
    using Grouping = core::FileTreeModel::Grouping;
    m_rowGrouping = Grouping(std::clamp(m_settings.fileGrouping(), 0, int(Grouping::ByReserved)));
    m_model.setGrouping(m_rowGrouping);

    m_groupBy->setAutoRaise(true);
    m_groupBy->setPopupMode(QToolButton::InstantPopup);
    m_groupBy->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_groupBy->setToolTip(core::L(QStringLiteral("files.group.buttonHint")));
    m_groupBy->setAccessibleName(core::L(QStringLiteral("files.group.menuTitle")));
    m_groupBy->setMenu(new QMenu(m_groupBy));
    rebuildGroupMenu();

    m_view->addOption(QStringLiteral("list-view"), core::L(QStringLiteral("files.view.list")));
    m_view->addOption(QStringLiteral("grid-view"), core::L(QStringLiteral("files.view.grid")));
    m_view->setToolTip(core::L(QStringLiteral("files.view.gridHint")));
    markTourAnchor(m_view, QStringLiteral("files.layout"));
    connect(m_view, &SegmentedToggle::currentIndexChanged, this, [this](int index) { setGrid(index == 1); });

    m_tileSize->setRange(kSmallestTile, kBiggestTile);
    m_tileSize->setValue(std::clamp(m_settings.fileTileSide(), kSmallestTile, kBiggestTile));
    m_tileSize->setFixedWidth(Theme::instance().size(QStringLiteral("column.size"), 96));
    m_tileSize->setToolTip(core::L(QStringLiteral("files.view.tileSizeHint")));
    m_tileSize->setAccessibleName(core::L(QStringLiteral("files.view.tileSize")));
    connect(m_tileSize, &QSlider::valueChanged, this, [this](int side) {
        m_settings.setFileTileSide(side);
        m_tiles->setTileSide(side);
        m_grid->setGridSize(m_tiles->sizeHint({}, {}));
        m_grid->doItemsLayout();
    });

    m_grid->setModel(&m_model);
    m_grid->setSelectionModel(m_rows->selectionModel());
    m_grid->setItemDelegate(m_tiles);
    m_grid->setViewMode(QListView::IconMode);
    m_grid->setResizeMode(QListView::Adjust);
    m_grid->setMovement(QListView::Static);
    m_grid->setUniformItemSizes(true);
    m_grid->setSpacing(themeSpace(QStringLiteral("xs")));
    m_grid->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_grid->setMouseTracking(true);
    m_grid->setFrameShape(QFrame::NoFrame);
    m_grid->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_grid, &QListView::customContextMenuRequested, this,
            [this](const QPoint &position) { emit contextMenuRequested(m_grid, position); });
    m_tiles->setTileSide(m_tileSize->value());
    m_grid->setGridSize(m_tiles->sizeHint({}, {}));
    m_grid->hide();
    m_tileSize->hide();

    if (m_settings.filesAsPictures()) {
        const QSignalBlocker quiet(m_view);
        m_view->setCurrentIndex(1);
        m_model.setGrouping(Grouping::Flat);
        m_groupBy->setEnabled(false);
    }
}

void FileListControls::addTo(QBoxLayout *toolbar)
{
    toolbar->addWidget(m_tileSize);
    toolbar->addWidget(m_groupBy);
    toolbar->addWidget(m_view);
}

bool FileListControls::showingGrid() const
{
    return m_view->currentIndex() == 1;
}

void FileListControls::setRepositoryRoot(const QString &root)
{
    m_tiles->setRepositoryRoot(root);
    m_grid->viewport()->update();
}

void FileListControls::setListShown(bool shown)
{
    m_listShown = shown;
    const bool grid = showingGrid();
    m_rowsFrame->setVisible(shown && !grid);
    m_grid->setVisible(shown && grid);
    m_tileSize->setVisible(grid);
}

void FileListControls::setEnabled(bool enabled)
{
    m_groupBy->setEnabled(enabled && !showingGrid());
    m_view->setEnabled(enabled);
}

void FileListControls::setGrid(bool grid)
{
    using Grouping = core::FileTreeModel::Grouping;
    if (m_view->currentIndex() != (grid ? 1 : 0)) {
        const QSignalBlocker quiet(m_view);
        m_view->setCurrentIndex(grid ? 1 : 0);
    }
    m_settings.setFilesAsPictures(grid);
    if (grid) {
        if (m_model.grouping() != Grouping::Flat)
            m_rowGrouping = m_model.grouping();
        m_model.setGrouping(Grouping::Flat);
    } else {
        m_model.setGrouping(m_rowGrouping);
    }
    m_groupBy->setEnabled(!grid);
    setListShown(m_listShown);
    emit arrangementChanged();
}

void FileListControls::rebuildGroupMenu()
{
    using Grouping = core::FileTreeModel::Grouping;
    struct Choice {
        Grouping grouping;
        const char *icon;
        const char *label;
    };
    static const Choice choices[] = {
        {Grouping::Folders, "folder", "files.group.byFolder"},
        {Grouping::ByDate, "history", "files.group.byDate"},
        {Grouping::BySize, "big-file", "files.group.bySize"},
        {Grouping::ByChange, "filter", "files.group.byChange"},
        {Grouping::ByReserved, "lock", "files.group.byReserved"},
        {Grouping::Flat, "list-view", "files.group.none"},
    };
    QMenu *menu = m_groupBy->menu();
    menu->clear();
    menu->addSection(core::L(QStringLiteral("files.group.menuTitle")));
    auto *group = new QActionGroup(menu);
    for (const Choice &choice : choices) {
        if (choice.grouping == Grouping::Flat)
            menu->addSeparator();
        QAction *action = menu->addAction(themeIcon(QString::fromLatin1(choice.icon)), core::L(QString::fromLatin1(choice.label)));
        action->setCheckable(true);
        action->setChecked(m_rowGrouping == choice.grouping);
        group->addAction(action);
        if (action->isChecked())
            m_groupBy->setIcon(themeIcon(QString::fromLatin1(choice.icon)));
        connect(action, &QAction::triggered, this, [this, grouping = choice.grouping] {
            m_rowGrouping = grouping;
            m_settings.setFileGrouping(int(grouping));
            m_model.setGrouping(grouping);
            rebuildGroupMenu();
            emit arrangementChanged();
        });
    }
}

} // namespace gitease::ui
