#include "ui/components/PanelSurface.h"
#include "ui/components/ProjectBadge.h"
#include "ui/pages/RepositoryTabs.h"

#include "core/fs/PathUtils.h"
#include "app/settings/AppSettings.h"
#include "core/i18n/Localization.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/OperationFeedback.h"
#include "ui/dialogs/LeaveVisitDialog.h"
#include "ui/dialogs/ProjectSettingsDialog.h"
#include "ui/pages/RepositoryPage.h"
#include "core/history/TimelineLayout.h"
#include "ui/components/Buttons.h"
#include "ui/components/RegionSplit.h"
#include "ui/shell/EditorLauncher.h"
#include "ui/shell/Shortcuts.h"
#include "core/service/GitOperation.h"
#include "core/service/OperationQueue.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/TimelineDelegate.h"
#include "ui/tutorial/TourAnchor.h"

#include <QApplication>
#include <QCursor>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QDrag>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QMimeData>
#include <QMouseEvent>
#include <QPointer>
#include <QHBoxLayout>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QStyleOption>
#include <QTabBar>
#include <QTabWidget>
#include <QDateTime>
#include <QTimer>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// The safety backup limits Settings holds, as the backend takes them.
core::BackupLimits backupLimits(const app::AppSettings &settings)
{
    return {settings.backupKeepCount(), settings.backupMaxBytes()};
}

/// What a dragged project tab carries: which strip it came from and which tab it was.
constexpr QLatin1StringView kTabMime{"application/x-gitease-project-tab"};
/// How long a project has to stay busy before its tab shows the ring, so a quick read never flickers.
constexpr qint64 kBusyShowDelayMs = 400;
/// How often the busy rings move, and how far each time.
constexpr int kSpinIntervalMs = 40;
constexpr int kSpinStepDegrees = 18;

/// How far the pointer may stray above or below the strip while reordering before the drag turns
/// into taking the tab out.
constexpr int kTearOffDistance = 30;

/// Every tab strip that exists, so a drop can find the strip a tab came from without trusting a
/// pointer that might be stale.
QList<RepositoryTabs *> &allStrips()
{
    static QList<RepositoryTabs *> strips;
    return strips;
}

/// Whether windows may place themselves; Wayland does not allow it, so a preview could not follow.
bool canPlaceWindows()
{
    return !QGuiApplication::platformName().startsWith(QLatin1StringView("wayland"));
}

/// The see-through picture of a tab and its project that follows the pointer while a tab is out
/// of every strip. It never takes focus or the mouse.
class TabDragPreview final : public QWidget {
public:
    TabDragPreview(const QPixmap &tab, const QPixmap &page)
        : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus
                               | Qt::WindowTransparentForInput | Qt::NoDropShadowWindowHint)
        , m_tab(tab)
        , m_page(page)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        const QSize tabSize = (QSizeF(m_tab.size()) / m_tab.devicePixelRatio()).toSize();
        const QSize pageSize = (QSizeF(m_page.size()) / m_page.devicePixelRatio()).toSize();
        resize(std::max(tabSize.width(), pageSize.width()), tabSize.height() + pageSize.height());
    }

    /// Where the pointer holds the picture, from its top-left corner.
    QPoint hotSpot;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        const QSize tabSize = (QSizeF(m_tab.size()) / m_tab.devicePixelRatio()).toSize();
        const QRectF page(0, tabSize.height(), width(), height() - tabSize.height());
        const qreal radius = Theme::instance().radius(QStringLiteral("sm"));
        painter.setOpacity(0.88);
        QPainterPath clip;
        clip.addRoundedRect(page, radius, radius);
        painter.save();
        painter.setClipPath(clip);
        painter.drawPixmap(page.toRect(), m_page);
        painter.restore();
        painter.setOpacity(1.0);
        painter.setPen(QPen(themeColor(QStringLiteral("color.line.selected")), 1));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(clip);
        painter.drawPixmap(QPoint(0, 0), m_tab);
    }

private:
    QPixmap m_tab;
    QPixmap m_page;
};

/// The one tab being dragged out of its strip, if any.
struct TabDrag {
    QPointer<RepositoryTabs> source;
    int index = -1;
    bool onlyTab = false;          ///< the whole window follows instead of a preview
    QPoint windowOffset;           ///< pointer to the window's top-left corner, for placing it
    QPointer<TabDragPreview> preview;
    QPointer<RepositoryTabs> target;
    int targetIndex = -1;
};

TabDrag &currentDrag()
{
    static TabDrag drag;
    return drag;
}

/// The project strip's own tab bar: reordering works as always; a tab dragged well above or below
/// the strip comes out and follows the pointer, and lands in whichever strip it is let go over.
/// The right end of the tab strip. The tab widget puts the page under the taller of the strip and this
/// corner's size hint, so the hint is the strip's height whatever margins centre the controls inside it:
/// a taller hint would push the page down, the offset with it, and the window, layout after layout.
class StripCorner final : public QWidget {
public:
    using QWidget::QWidget;

    /// Keeps the corner as tall as the strip, `height`.
    void setStripHeight(int height)
    {
        if (height == m_stripHeight)
            return;
        m_stripHeight = height;
        setFixedHeight(height);
        updateGeometry();
    }

    /// The controls' width at the strip's height.
    QSize sizeHint() const override { return pinned(QWidget::sizeHint()); }
    /// As sizeHint(): never taller than the strip.
    QSize minimumSizeHint() const override { return pinned(QWidget::minimumSizeHint()); }

private:
    /// `size` with the strip's height, once it is known.
    QSize pinned(QSize size) const
    {
        if (m_stripHeight > 0)
            size.setHeight(m_stripHeight);
        return size;
    }

    int m_stripHeight = 0;
};

class ProjectTabBar final : public QTabBar {
public:
    ProjectTabBar(RepositoryTabs *owner, QWidget *parent)
        : QTabBar(parent)
        , m_owner(owner)
    {
        setAcceptDrops(true);
    }

    /// Shows where a dropped tab would go: a line before tab `index` (after the last one when it is
    /// count()), or nothing for -1.
    void setDropIndicator(int index)
    {
        if (index == m_dropIndicator)
            return;
        m_dropIndicator = index;
        update();
    }

    /// The position a tab let go at `local` would take.
    int insertionIndexAt(const QPoint &local) const
    {
        for (int i = 0; i < count(); ++i) {
            if (isTabVisible(i) && local.x() < tabRect(i).center().x())
                return i;
        }
        return count();
    }

    /// Called whenever the tabs move or the bar resizes, to keep the [+] after the last tab.
    std::function<void()> m_onLayout;

    /// Tab `index` painted on its own as the chosen tab, at this bar's pixel ratio, for the picture
    /// that follows the pointer; the bar's own pixels are mid-slide while a pressed tab settles.
    QPixmap tabPicture(int index) const
    {
        const QRect rect = tabRect(index);
        const qreal ratio = devicePixelRatioF();
        QPixmap picture((QSizeF(rect.size()) * ratio).toSize());
        picture.setDevicePixelRatio(ratio);
        picture.fill(Qt::transparent);
        QPainter painter(&picture);
        QStyleOptionTab option;
        initStyleOption(&option, index);
        option.rect = QRect(QPoint(0, 0), rect.size());
        option.state |= QStyle::State_Selected;
        style()->drawControl(QStyle::CE_TabBarTab, &option, &painter, this);
        if (QWidget *close = tabButton(index, QTabBar::RightSide)) {
            QStyleOption closeOption;
            closeOption.initFrom(close);
            closeOption.rect = style()->subElementRect(QStyle::SE_TabBarTabRightButton, &option, this);
            closeOption.state |= QStyle::State_Enabled;
            style()->drawPrimitive(QStyle::PE_IndicatorTabClose, &closeOption, &painter, close);
        }
        return picture;
    }

protected:
    void tabLayoutChange() override
    {
        QTabBar::tabLayoutChange();
        if (m_onLayout)
            m_onLayout();
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QTabBar::resizeEvent(event);
        if (m_onLayout)
            m_onLayout();
    }

    void moveEvent(QMoveEvent *event) override
    {
        QTabBar::moveEvent(event);
        if (m_onLayout)
            m_onLayout();
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        m_pressed = event->button() == Qt::LeftButton ? tabAt(event->position().toPoint()) : -1;
        if (!m_owner->isProjectTab(m_pressed))
            m_pressed = -1;
        m_pressPoint = event->position().toPoint();
        QTabBar::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const QPoint at = event->position().toPoint();
        if (m_dragging) {
            m_owner->dragTabTo(event->globalPosition().toPoint());
            return;
        }
        if (m_pressed >= 0 && (event->buttons() & Qt::LeftButton)
            && !rect().adjusted(-kTearOffDistance, -kTearOffDistance, kTearOffDistance, kTearOffDistance).contains(at)) {
            const int index = m_pressed;
            m_pressed = -1;
            QMouseEvent release(QEvent::MouseButtonRelease, event->position(), event->globalPosition(), Qt::LeftButton,
                                Qt::NoButton, event->modifiers());
            QTabBar::mouseReleaseEvent(&release);
            if (!canPlaceWindows()) {
                m_owner->startTabDrag(index);
                return;
            }
            m_dragging = true;
            grabKeyboard();
            m_owner->beginTabDrag(index, m_pressPoint - tabRect(index).topLeft(), event->globalPosition().toPoint());
            return;
        }
        QTabBar::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        m_pressed = -1;
        if (event->button() == Qt::MiddleButton && !m_dragging && tabsClosable()) {
            if (const int index = tabAt(event->position().toPoint()); index >= 0) {
                emit tabCloseRequested(index);
                event->accept();
                return;
            }
        }
        if (m_dragging) {
            stopDragging();
            m_owner->dropTab(event->globalPosition().toPoint());
            return;
        }
        QTabBar::mouseReleaseEvent(event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (m_dragging && event->key() == Qt::Key_Escape) {
            stopDragging();
            m_owner->cancelTabDrag();
            return;
        }
        QTabBar::keyPressEvent(event);
    }

    void paintEvent(QPaintEvent *event) override
    {
        QTabBar::paintEvent(event);
        if (m_dropIndicator < 0 || count() == 0)
            return;
        int x = 0;
        if (m_dropIndicator < count())
            x = tabRect(m_dropIndicator).left();
        else
            for (int i = count() - 1; i >= 0; --i)
                if (isTabVisible(i)) {
                    x = tabRect(i).right();
                    break;
                }
        QPainter painter(this);
        const int width = Theme::instance().size(QStringLiteral("focusRing"), 2);
        painter.fillRect(QRect(x - width / 2, 2, width, height() - 4), themeColor(QStringLiteral("color.line.selected")));
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (RepositoryTabs::carriesTab(event->mimeData()))
            event->acceptProposedAction();
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        if (RepositoryTabs::carriesTab(event->mimeData()))
            event->acceptProposedAction();
    }

    void dropEvent(QDropEvent *event) override
    {
        const int at = tabAt(event->position().toPoint());
        if (m_owner->acceptTabDrop(event->mimeData(), at < 0 ? count() : at))
            event->acceptProposedAction();
    }

private:
    void stopDragging()
    {
        m_dragging = false;
        releaseKeyboard();
    }

    RepositoryTabs *m_owner;
    int m_pressed = -1;
    QPoint m_pressPoint;
    bool m_dragging = false;
    int m_dropIndicator = -1;
};

ProjectTabBar *projectBar(QTabWidget *tabs)
{
    return static_cast<ProjectTabBar *>(tabs->tabBar());
}

/// A tab widget whose strip is a ProjectTabBar.
class ProjectTabWidget final : public QTabWidget {
public:
    ProjectTabWidget(RepositoryTabs *owner, QWidget *parent)
        : QTabWidget(parent)
    {
        setTabBar(new ProjectTabBar(owner, this));
    }
};

} // namespace

RepositoryTabs::RepositoryTabs(BackendFactory makeBackend, const platform::IPlatform &platform,
                               HostSession &session, app::AppSettings &settings, QWidget *parent)
    : QWidget(parent)
    , m_makeBackend(std::move(makeBackend))
    , m_platform(platform)
    , m_session(session)
    , m_settings(settings)
    , m_tabs(new ProjectTabWidget(this, this))
    , m_spinner(new QTimer(this))
{
    m_spinner->setInterval(kSpinIntervalMs);
    connect(m_spinner, &QTimer::timeout, this, [this] {
        if (Motion::enabled())
            m_spinPhase = (m_spinPhase + kSpinStepDegrees) % 360;
        const QList<core::IGitBackend *> busy = m_busySince.keys();
        for (core::IGitBackend *backend : busy)
            updateTabVersion(backend);
    });
    allStrips().append(this);
    m_tabs->setMovable(true);        // drag one project's tab into another order
    m_tabs->setTabsClosable(true);
    m_tabs->setDocumentMode(true);
    m_tabs->setElideMode(Qt::ElideRight);

    connect(m_tabs, &QTabWidget::tabCloseRequested, this, [this](int index) { requestCloseTab(index); });
    // Right-click on a project's tab: what its close button and dragging it out already do, and its folder.
    m_tabs->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tabs->tabBar(), &QWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        const int index = m_tabs->tabBar()->tabAt(position);
        if (!isProjectTab(index))
            return;
        const QString root = m_open.at(index).root;
        QMenu menu(this);
        menu.setToolTipsVisible(true);
        QAction *folder = menu.addAction(themeIcon(QStringLiteral("open-folder")), core::L(QStringLiteral("changes.showFolder")));
        QAction *newWindow = menu.addAction(themeIcon(QStringLiteral("pop-out")), core::L(QStringLiteral("shell.tabNewWindow")));
        newWindow->setToolTip(core::L(QStringLiteral("shell.tabNewWindowHint")));
        newWindow->setEnabled(m_open.size() > 1);
        menu.addSeparator();
        QAction *close = menu.addAction(themeIcon(QStringLiteral("close")), core::L(QStringLiteral("shell.tabClose")));
        const QPoint where = m_tabs->tabBar()->mapToGlobal(position);
        const QAction *chosen = menu.exec(where);
        const int now = m_tabs->tabBar()->tabAt(position);
        if (!chosen || now != index || !isProjectTab(now))
            return;
        if (chosen == folder)
            emit showFolderRequested(root);
        else if (chosen == newWindow)
            emit tearOffRequested(index, where - QPoint(window()->width() / 3, 16));
        else if (chosen == close)
            requestCloseTab(index);
    });
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        Tab *tab = tabAt(index);
        if (tab)
            ensurePage(*tab);
        emit currentProjectChanged(tab ? tab->backend : nullptr);
    });
    // Dragging a tab changes what "the tabs that were open" means, in order. The Projects tab stays
    // last, so a move that would put it anywhere else is turned back.
    connect(m_tabs->tabBar(), &QTabBar::tabMoved, this, [this](int from, int to) {
        if (m_welcome && m_tabs->indexOf(m_welcome) != m_tabs->count() - 1) {
            const QSignalBlocker blocker(m_tabs->tabBar());
            m_tabs->tabBar()->moveTab(to, from);
            return;
        }
        if (from >= 0 && from < m_open.size() && to >= 0 && to < m_open.size())
            m_open.move(from, to);
        emit openProjectsChanged();
    });

    // The right end of the tab strip: the rail toggle, then "Open in…" (docs/07). New projects come from the [+]
    // right after the last tab.
    auto *corner = new StripCorner(this);
    auto *cornerLayout = new QHBoxLayout(corner);
    cornerLayout->setContentsMargins(0, 0, themeSpace(QStringLiteral("sm")), 0);
    cornerLayout->setSpacing(themeSpace(QStringLiteral("xs")));
    cornerLayout->setAlignment(Qt::AlignVCenter);
    // "Open in Unity" for the project in front: GitEase as the launcher of its program.
    auto *launcher = new EditorLauncherButton(corner);
    markTourAnchor(launcher, QStringLiteral("tabs.openIn"));
    launcher->setOpenSettings([this] {
        if (RepositoryPage *page = currentPage())
            page->openProjectSettings(ProjectSettingsDialog::Page::Editor);
    });
    connect(this, &RepositoryTabs::currentProjectChanged, launcher, &EditorLauncherButton::setBackend);
    RegionLayouts &layouts = RegionLayouts::instance();
    auto *railToggle = new IconButton(QStringLiteral("panel-left"), QString(), corner);
    const auto showRailState = [railToggle](bool hidden) {
        railToggle->setToolTip(Shortcuts::tip(core::L(hidden ? QStringLiteral("shell.showRail") : QStringLiteral("shell.hideRail")),
                                              QStringLiteral("toggleRail")));
    };
    showRailState(layouts.railHidden());
    connect(&layouts, &RegionLayouts::railHiddenChanged, railToggle, showRailState);
    connect(railToggle, &QToolButton::clicked, this, [] { RegionLayouts::instance().setRailHidden(!RegionLayouts::instance().railHidden()); });
    cornerLayout->addWidget(railToggle);
    cornerLayout->addWidget(launcher); // rightmost; signing in lives in the rail foot, Settings and the profile
    m_newTab = new IconButton(QStringLiteral("new-version"), core::L(QStringLiteral("shell.newTab")), m_tabs);
    connect(m_newTab, &QToolButton::clicked, this, &RepositoryTabs::newTabRequested);
    // The tab widget pins the corner's bottom to the top of the page, a little below the strip's line; the
    // corner's margins take up that offset, so its controls centre on the strip.
    static_cast<ProjectTabBar *>(m_tabs->tabBar())->m_onLayout = [this, corner, cornerLayout] {
        placeNewTabButton();
        const QRect bar = m_tabs->tabBar()->geometry();
        if (bar.height() <= 0)
            return;
        corner->setStripHeight(bar.height());
        if (corner->height() != bar.height())
            return; // the margins follow at the next layout, once it stands there
        const int shift = corner->geometry().center().y() - bar.center().y();
        QMargins margins = cornerLayout->contentsMargins();
        margins.setTop(std::max(0, -2 * shift));
        margins.setBottom(std::max(0, 2 * shift));
        if (margins != cornerLayout->contentsMargins())
            cornerLayout->setContentsMargins(margins);
    };
    m_tabs->setCornerWidget(corner, Qt::TopRightCorner);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_tabs);
}

RepositoryTabs::~RepositoryTabs()
{
    allStrips().removeAll(this);
}

void RepositoryTabs::updateTabVersion(core::IGitBackend *backend)
{
    for (int i = 0; i < m_open.size(); ++i) {
        if (m_open.at(i).backend != backend)
            continue;
        const core::RepoStatus &status = backend->state()->status();
        const QString version = status.detached ? QString() : status.versionName;
        updateTabText(i);
        const qreal ratio = m_tabs->devicePixelRatioF();
        QPixmap dot(QSize(24, 24) * ratio);
        dot.setDevicePixelRatio(ratio);
        dot.fill(Qt::transparent);
        QPainter painter(&dot);
        painter.setRenderHint(QPainter::Antialiasing);
        if (status.needsDecisions()) {
            painter.drawPixmap(QRect(4, 4, 16, 16), Icons::instance().pixmap(QStringLiteral("conflict"), 16,
                                                                             themeColor(QStringLiteral("color.state.conflict"))));
        } else {
            const core::ProjectConfig::ProjectLook look = shownProjectLook(m_open.at(i).root);
            paintProjectBadge(painter, QRectF(2, 2, 19, 19), look,
                              look.icon == core::ProjectConfig::kPictureIcon ? projectPicture(m_open.at(i).root) : QPixmap());
            if (!version.isEmpty()) {
                painter.setPen(QPen(themeColor(QStringLiteral("color.bg.base")), 1.5));
                painter.setBrush(TimelineDelegate::laneColor(core::versionColors({version}).value(version)));
                painter.drawEllipse(QRectF(15, 15, 8, 8));
            }
        }
        if (showsBusy(backend)) {
            painter.setPen(QPen(themeColor(QStringLiteral("color.accent.text")), 2, Qt::SolidLine, Qt::RoundCap));
            painter.setBrush(Qt::NoBrush);
            painter.drawArc(QRectF(3, 3, 18, 18), -m_spinPhase * 16, 270 * 16);
        }
        painter.end();
        m_tabs->setTabIcon(i, QIcon(dot));
        QStringList tip{core::PathUtils::displayPath(m_open.at(i).root)};
        if (!version.isEmpty())
            tip << core::L(QStringLiteral("shell.onVersion"), {{QStringLiteral("version"), version}});
        if (status.needsDecisions())
            tip << core::L(QStringLiteral("shell.tabDecisions"));
        if (showsBusy(backend))
            tip << core::L(QStringLiteral("shell.tabBusy"));
        m_tabs->setTabToolTip(i, tip.join(QLatin1Char('\n')));
    }
}

int RepositoryTabs::count() const
{
    return m_tabs->count();
}

int RepositoryTabs::activeIndex() const
{
    return m_tabs->currentIndex();
}

int RepositoryTabs::indexOfRoot(const QString &root) const
{
    const QString wanted = QFileInfo(root).absoluteFilePath();
    for (int i = 0; i < m_open.size(); ++i) {
        if (QFileInfo(m_open.at(i).root).absoluteFilePath() == wanted)
            return i;
    }
    return -1;
}

RepositoryTabs::Tab *RepositoryTabs::tabAt(int index)
{
    return index >= 0 && index < m_open.size() ? &m_open[index] : nullptr;
}

QString RepositoryTabs::currentRoot() const
{
    const int index = m_tabs->currentIndex();
    return index >= 0 && index < m_open.size() ? m_open.at(index).root : QString();
}

core::IGitBackend *RepositoryTabs::currentBackend() const
{
    const int index = m_tabs->currentIndex();
    return index >= 0 && index < m_open.size() ? m_open.at(index).backend : nullptr;
}

RepositoryPage *RepositoryTabs::currentPage() const
{
    const int index = m_tabs->currentIndex();
    return index >= 0 && index < m_open.size() ? m_open.at(index).page : nullptr;
}

QStringList RepositoryTabs::openRoots() const
{
    QStringList roots;
    for (const Tab &tab : m_open)
        roots.append(tab.root);
    return roots;
}

void RepositoryTabs::openProject(const QString &root)
{
    if (const int existing = indexOfRoot(root); existing >= 0) {
        // Opening a project that is already open means "show me that one", not "open it twice".
        m_tabs->setCurrentIndex(existing);
        return;
    }
    addTab(root);
}

void RepositoryTabs::addTab(const QString &root, bool front)
{
    Tab tab;
    tab.root = root;
    tab.backend = m_makeBackend(this);
    if (!tab.backend)
        return;
    tab.backend->setBackupLimits(backupLimits(m_settings));
    tab.host = new QWidget(m_tabs);
    auto *hostLayout = new QVBoxLayout(tab.host);
    hostLayout->setContentsMargins(0, 0, 0, 0);
    if (front)
        ensurePage(tab);

    const bool fromWelcome = front && m_welcome && m_tabs->currentWidget() == m_welcome;
    m_open.append(tab);
    const int index = m_tabs->insertTab(int(m_open.size()) - 1, tab.host, QFileInfo(root).fileName());
    m_tabs->setTabToolTip(index, core::PathUtils::displayPath(root));
    if (front)
        m_tabs->setCurrentIndex(index);
    if (fromWelcome)
        closeWelcomeTab();

    core::IGitBackend *backend = tab.backend;
    connect(backend->state(), &core::RepositoryState::statusChanged, this, [this, backend] { updateTabVersion(backend); });
    watchBusy(backend);
    whenSucceeded(this, backend->openRepository(root), [this, backend] {
        // The tab may have been dragged elsewhere, or closed, while the project was opening.
        int at = -1;
        for (int i = 0; i < m_open.size(); ++i) {
            if (m_open.at(i).backend == backend)
                at = i;
        }
        if (at < 0)
            return;
        m_open[at].root = backend->state()->root();
        updateTabText(at);
        emit projectOpened(m_open.at(at).root);
        emit openProjectsChanged();
        if (m_tabs->currentIndex() == at)
            emit currentProjectChanged(backend);
    });
}

void RepositoryTabs::ensurePage(Tab &tab)
{
    if (tab.page || !tab.host)
        return;
    tab.page = new RepositoryPage(*tab.backend, m_platform, m_session, m_settings, tab.host);
    tab.page->setAdvancedMode(m_settings.advancedMode());
    tab.host->layout()->addWidget(tab.page);
}

void RepositoryTabs::updateTabText(int index)
{
    Tab *tab = tabAt(index);
    if (!tab)
        return;
    m_tabs->setTabText(index, shownProjectLook(tab->root).name);
    m_tabs->setTabToolTip(index, core::PathUtils::displayPath(tab->root));
}

void RepositoryTabs::showWelcomeTab(QWidget *page)
{
    if (m_welcome) {
        page->deleteLater();
        m_tabs->setCurrentWidget(m_welcome);
        return;
    }
    m_welcome = page;
    const int index = m_tabs->addTab(page, core::L(QStringLiteral("shell.projectsTab")));
    m_tabs->setCurrentIndex(index);
}

void RepositoryTabs::closeWelcomeTab()
{
    if (!m_welcome)
        return;
    QWidget *page = m_welcome;
    m_welcome = nullptr;
    m_tabs->removeTab(m_tabs->indexOf(page));
    page->deleteLater();
}

void RepositoryTabs::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const QRect bar = m_tabs->tabBar()->geometry().translated(m_tabs->pos());
    paintPanelSurface(painter, QRect(0, 0, width(), bar.bottom() + 1), QStringLiteral("color.bg.canvas"), Qt::BottomEdge);
}

void RepositoryTabs::placeNewTabButton()
{
    if (!m_newTab)
        return;
    const QTabBar *bar = m_tabs->tabBar();
    const int gap = themeSpace(QStringLiteral("xs"));
    const QSize size = m_newTab->sizeHint();
    int x = bar->geometry().left() + gap;
    if (bar->count() > 0)
        x = bar->geometry().left() + bar->tabRect(bar->count() - 1).right() + gap + 1;
    const QWidget *corner = m_tabs->cornerWidget(Qt::TopRightCorner);
    const int limit = m_tabs->width() - (corner && corner->isVisible() ? corner->sizeHint().width() : 0) - size.width() - gap;
    m_newTab->setGeometry(std::min(x, limit), bar->geometry().top() + (bar->height() - size.height()) / 2, size.width(), size.height());
    m_newTab->raise();
    m_newTab->show();
}

void RepositoryTabs::closeTab(int index)
{
    if (m_welcome && m_tabs->widget(index) == m_welcome) {
        closeWelcomeTab();
        if (m_open.isEmpty()) {
            emit currentProjectChanged(nullptr);
            emit lastTabClosed();
        }
        return;
    }
    Tab *tab = tabAt(index);
    if (!tab)
        return;
    // The project is closed properly first: an operation still running belongs to this backend and
    // has to be told, rather than finding its widgets gone.
    tab->backend->closeRepository();
    QWidget *host = tab->host;
    core::IGitBackend *backend = tab->backend;
    const QString root = tab->root;
    m_open.removeAt(index);
    m_tabs->removeTab(index);
    disconnect(backend->queue(), nullptr, this, nullptr);
    m_busySince.remove(backend);
    host->deleteLater();
    if (auto *object = dynamic_cast<QObject *>(backend))
        object->deleteLater();

    emit projectClosed(root);
    emit openProjectsChanged();
    if (m_open.isEmpty()) {
        closeWelcomeTab();
        emit currentProjectChanged(nullptr);
        emit lastTabClosed();
    }
}

void RepositoryTabs::requestCloseTab(int index)
{
    const Tab *tab = tabAt(index);
    if (!tab || !tab->backend->state()->status().isVisiting()) {
        closeTab(index);
        return;
    }
    const QString root = tab->root;
    confirmLeavingVisits(this, {tab->backend}, Leaving::Close, [this, root] {
        const int current = indexOfRoot(root);
        if (current >= 0)
            closeTab(current);
    });
}

void RepositoryTabs::closeCurrent()
{
    requestCloseTab(m_tabs->currentIndex());
}

QList<core::IGitBackend *> RepositoryTabs::visitingProjects() const
{
    QList<core::IGitBackend *> visiting;
    for (const Tab &tab : m_open) {
        if (tab.backend->state()->status().isVisiting())
            visiting.append(tab.backend);
    }
    return visiting;
}

void RepositoryTabs::restore(const QStringList &roots, int activeIndex)
{
    int position = 0;
    for (int i = 0; i < roots.size(); ++i) {
        const QString &root = roots.at(i);
        if (!QFileInfo(root).isDir() || indexOfRoot(root) >= 0)
            continue;
        addTab(root, i == activeIndex || (activeIndex < 0 && position == 0));
        ++position;
    }
    if (activeIndex >= 0 && activeIndex < m_tabs->count())
        m_tabs->setCurrentIndex(activeIndex);
}

void RepositoryTabs::stepThrough(int step)
{
    const int total = m_tabs->count();
    if (total < 2)
        return;
    const int next = ((m_tabs->currentIndex() + step) % total + total) % total;
    m_tabs->setCurrentIndex(next);
}

RepositoryTabs::Detached RepositoryTabs::detachTab(int index)
{
    if (index < 0 || index >= m_open.size())
        return {};
    ensurePage(m_open[index]);
    Detached tab = m_open.takeAt(index);
    m_tabs->removeTab(index);
    disconnect(tab.backend->state(), nullptr, this, nullptr);
    disconnect(tab.backend->queue(), nullptr, this, nullptr);
    m_busySince.remove(tab.backend);
    tab.host->setParent(nullptr);
    emit openProjectsChanged();
    if (m_tabs->count() == 0) {
        emit currentProjectChanged(nullptr);
        emit emptied();
    }
    return tab;
}

void RepositoryTabs::adoptTab(const Detached &tab, int index)
{
    if (!tab.isValid())
        return;
    tab.backend->setParent(this);
    const int at = index < 0 || index > m_open.size() ? int(m_open.size()) : index;
    m_open.insert(at, tab);
    m_tabs->insertTab(at, tab.host, QFileInfo(tab.root).fileName());
    m_tabs->setTabToolTip(at, core::PathUtils::displayPath(tab.root));
    m_tabs->setCurrentIndex(at);
    watchTab(tab.backend);
    updateTabVersion(tab.backend);
    emit openProjectsChanged();
    if (tab.backend->state()->isOpen())
        emit projectOpened(tab.root);
    emit currentProjectChanged(tab.backend);
}

bool RepositoryTabs::showsBusy(core::IGitBackend *backend) const
{
    const auto since = m_busySince.constFind(backend);
    return since != m_busySince.constEnd() && QDateTime::currentMSecsSinceEpoch() - *since >= kBusyShowDelayMs;
}

void RepositoryTabs::watchBusy(core::IGitBackend *backend)
{
    const auto follow = [this, backend](bool busy) {
        if (busy)
            m_busySince.insert(backend, QDateTime::currentMSecsSinceEpoch());
        else
            m_busySince.remove(backend);
        if (m_busySince.isEmpty())
            m_spinner->stop();
        else if (!m_spinner->isActive())
            m_spinner->start();
        updateTabVersion(backend);
    };
    connect(backend->queue(), &core::OperationQueue::busyChanged, this, follow);
    follow(backend->queue()->isBusy());
}

void RepositoryTabs::watchTab(core::IGitBackend *backend)
{
    watchBusy(backend);
    connect(backend->state(), &core::RepositoryState::statusChanged, this, [this, backend] { updateTabVersion(backend); });
    if (!backend->state()->isOpen()) {
        connect(backend->state(), &core::RepositoryState::opened, this, [this, backend] {
            for (int i = 0; i < m_open.size(); ++i) {
                if (m_open.at(i).backend != backend)
                    continue;
                m_open[i].root = backend->state()->root();
                updateTabText(i);
                emit projectOpened(m_open.at(i).root);
                emit openProjectsChanged();
            }
        }, Qt::SingleShotConnection);
    }
}

bool RepositoryTabs::carriesTab(const QMimeData *payload)
{
    return payload && payload->hasFormat(QString(kTabMime));
}

void RepositoryTabs::startTabDrag(int index)
{
    if (index < 0 || index >= m_open.size())
        return;
    auto *payload = new QMimeData;
    payload->setData(QString(kTabMime), QByteArray::number(quintptr(this)) + ':' + QByteArray::number(index));
    auto *drag = new QDrag(this);
    drag->setMimeData(payload);
    const QRect tabRect = m_tabs->tabBar()->tabRect(index);
    const QPixmap picture = m_tabs->tabBar()->grab(tabRect);
    drag->setPixmap(picture);
    drag->setHotSpot(QPoint(picture.width() / 2, picture.height() / 2));
    const QPointer<RepositoryTabs> self(this);
    const Qt::DropAction done = drag->exec(Qt::MoveAction);
    if (!self || done == Qt::MoveAction)
        return;
    // Dropped away from every strip: the tab becomes a window of its own, unless it is the only
    // tab here, whose window already is exactly that.
    if (index < m_open.size() && m_open.size() > 1)
        emit tearOffRequested(index, QCursor::pos() - QPoint(window()->width() / 3, 16));
}

void RepositoryTabs::beginTabDrag(int index, const QPoint &grabInTab, const QPoint &globalPosition)
{
    if (index < 0 || index >= m_open.size())
        return;
    TabDrag &drag = currentDrag();
    drag = {};
    drag.source = this;
    drag.index = index;
    drag.onlyTab = m_open.size() == 1;
    QWidget *window = this->window();
    QTabBar *bar = m_tabs->tabBar();
    // The tab lands first in its new strip, so the window is placed by where the strip starts.
    const QPoint tabInWindow = bar->mapToGlobal(QPoint(0, bar->tabRect(index).top())) - window->frameGeometry().topLeft();
    drag.windowOffset = tabInWindow + grabInTab;
    if (!drag.onlyTab) {
        const int width = Theme::instance().size(QStringLiteral("tabDragPreview"), 480);
        const QPixmap page = window->grab().scaledToWidth(width * window->devicePixelRatioF(), Qt::SmoothTransformation);
        QPixmap scaled = page;
        scaled.setDevicePixelRatio(window->devicePixelRatioF());
        auto *preview = new TabDragPreview(static_cast<ProjectTabBar *>(bar)->tabPicture(index), scaled);
        preview->hotSpot = grabInTab;
        drag.preview = preview;
        bar->setTabVisible(index, false);
    }
    dragTabTo(globalPosition);
}

void RepositoryTabs::dragTabTo(const QPoint &globalPosition)
{
    TabDrag &drag = currentDrag();
    if (!drag.source)
        return;
    RepositoryTabs *over = nullptr;
    QWidget *front = QApplication::topLevelAt(globalPosition);
    for (RepositoryTabs *strip : std::as_const(allStrips())) {
        if (!strip->isVisible() || (drag.onlyTab && strip == drag.source))
            continue;
        QTabBar *bar = strip->m_tabs->tabBar();
        const QRect area(bar->mapToGlobal(QPoint(0, 0)), QSize(strip->m_tabs->width(), bar->height()));
        if (!area.adjusted(0, -kTearOffDistance / 2, 0, kTearOffDistance / 2).contains(globalPosition))
            continue;
        if (!over || strip->window() == front)
            over = strip;
    }
    if (drag.target && drag.target != over)
        projectBar(drag.target->m_tabs)->setDropIndicator(-1);
    // A window following the pointer would cover the strip it is about to join.
    if (drag.onlyTab && over && over != drag.target) {
        over->window()->raise();
    } else if (drag.onlyTab && !over && drag.target) {
        drag.source->window()->raise();
    }
    drag.target = over;
    if (over) {
        ProjectTabBar *bar = projectBar(over->m_tabs);
        drag.targetIndex = bar->insertionIndexAt(bar->mapFromGlobal(globalPosition));
        bar->setDropIndicator(drag.targetIndex);
        if (drag.preview)
            drag.preview->hide();
        return;
    }
    if (drag.onlyTab) {
        drag.source->window()->move(globalPosition - drag.windowOffset);
        return;
    }
    if (drag.preview) {
        drag.preview->move(globalPosition - drag.preview->hotSpot);
        drag.preview->show();
    }
}

void RepositoryTabs::dropTab(const QPoint &globalPosition)
{
    dragTabTo(globalPosition);
    TabDrag drag = currentDrag();
    currentDrag() = {};
    if (drag.preview)
        drag.preview->deleteLater();
    if (!drag.source)
        return;
    QTabBar *sourceBar = drag.source->m_tabs->tabBar();
    if (drag.index < sourceBar->count())
        sourceBar->setTabVisible(drag.index, true);
    if (drag.target) {
        projectBar(drag.target->m_tabs)->setDropIndicator(-1);
        if (drag.target == drag.source) {
            const int to = std::clamp(drag.targetIndex > drag.index ? drag.targetIndex - 1 : drag.targetIndex, 0, int(m_open.size()) - 1);
            sourceBar->moveTab(drag.index, to);
            m_tabs->setCurrentIndex(to);
            return;
        }
        RepositoryTabs *target = drag.target;
        target->adoptTab(drag.source->detachTab(drag.index), drag.targetIndex);
        target->window()->activateWindow();
        target->window()->raise();
        return;
    }
    if (!drag.onlyTab)
        emit drag.source->tearOffRequested(drag.index, globalPosition - drag.windowOffset);
}

void RepositoryTabs::cancelTabDrag()
{
    TabDrag drag = currentDrag();
    currentDrag() = {};
    if (drag.preview)
        drag.preview->deleteLater();
    if (drag.target)
        projectBar(drag.target->m_tabs)->setDropIndicator(-1);
    if (drag.source && drag.index < drag.source->m_tabs->count()) {
        drag.source->m_tabs->tabBar()->setTabVisible(drag.index, true);
        drag.source->m_tabs->setCurrentIndex(drag.index);
    }
}

bool RepositoryTabs::acceptTabDrop(const QMimeData *payload, int index)
{
    if (!carriesTab(payload))
        return false;
    const QList<QByteArray> parts = payload->data(QString(kTabMime)).split(':');
    if (parts.size() != 2)
        return false;
    const quintptr sourceId = parts.at(0).toULongLong();
    const int sourceIndex = parts.at(1).toInt();
    RepositoryTabs *source = nullptr;
    for (RepositoryTabs *strip : std::as_const(allStrips())) {
        if (quintptr(strip) == sourceId)
            source = strip;
    }
    if (!source || sourceIndex < 0 || sourceIndex >= source->m_open.size())
        return false;
    if (source == this) {
        const int to = std::clamp(index, 0, int(m_open.size()) - 1);
        m_tabs->tabBar()->moveTab(sourceIndex, to);
        m_tabs->setCurrentIndex(to);
        return true;
    }
    adoptTab(source->detachTab(sourceIndex), index);
    return true;
}

void RepositoryTabs::setAdvancedMode(bool advanced)
{
    for (Tab &tab : m_open) {
        if (tab.page)
            tab.page->setAdvancedMode(advanced);
    }
}

void RepositoryTabs::applyBackupLimits()
{
    for (Tab &tab : m_open) {
        if (tab.backend)
            tab.backend->setBackupLimits(backupLimits(m_settings));
    }
}

void RepositoryTabs::rebuildPages()
{
    for (int i = 0; i < m_open.size(); ++i) {
        Tab &tab = m_open[i];
        RepositoryPage *old = std::exchange(tab.page, nullptr);
        if (!old)
            continue;
        old->hide();
        old->deleteLater();
        ensurePage(tab);
    }
}

} // namespace gitease::ui
