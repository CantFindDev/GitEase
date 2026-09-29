#include "ui/pages/RepositoryTabs.h"

#include "core/fs/PathUtils.h"
#include "app/settings/AppSettings.h"
#include "core/i18n/Localization.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/OperationFeedback.h"
#include "ui/pages/RepositoryPage.h"
#include "core/history/TimelineLayout.h"
#include "ui/components/Buttons.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/AccountButton.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QApplication>
#include <QCursor>
#include <QDrag>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QMimeData>
#include <QMouseEvent>
#include <QPointer>
#include <QHBoxLayout>
#include <QMenu>
#include <QPainter>
#include <QTabBar>
#include <QTabWidget>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// What a dragged project tab carries: which strip it came from and which tab it was.
constexpr QLatin1StringView kTabMime{"application/x-gitease-project-tab"};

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

/// The project strip's own tab bar: reordering works as always, dragging a tab well above or below
/// the strip takes it out, and tabs from other windows can be dropped on it.
class ProjectTabBar final : public QTabBar {
public:
    ProjectTabBar(RepositoryTabs *owner, QWidget *parent)
        : QTabBar(parent)
        , m_owner(owner)
    {
        setAcceptDrops(true);
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        m_dragged = event->button() == Qt::LeftButton ? tabAt(event->position().toPoint()) : -1;
        QTabBar::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const QPoint at = event->position().toPoint();
        if (m_dragged >= 0 && (event->buttons() & Qt::LeftButton)
            && !rect().adjusted(-kTearOffDistance, -kTearOffDistance, kTearOffDistance, kTearOffDistance).contains(at)) {
            const int index = m_dragged;
            m_dragged = -1;
            QMouseEvent release(QEvent::MouseButtonRelease, event->position(), event->globalPosition(), Qt::LeftButton,
                                Qt::NoButton, event->modifiers());
            QTabBar::mouseReleaseEvent(&release);
            m_owner->startTabDrag(index);
            return;
        }
        QTabBar::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        m_dragged = -1;
        QTabBar::mouseReleaseEvent(event);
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
    RepositoryTabs *m_owner;
    int m_dragged = -1;
};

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
                               GitHubSession &session, app::AppSettings &settings, QWidget *parent)
    : QWidget(parent)
    , m_makeBackend(std::move(makeBackend))
    , m_platform(platform)
    , m_session(session)
    , m_settings(settings)
    , m_tabs(new ProjectTabWidget(this, this))
{
    allStrips().append(this);
    m_tabs->setMovable(true);        // drag one project's tab into another order
    m_tabs->setTabsClosable(true);
    m_tabs->setDocumentMode(true);
    m_tabs->setElideMode(Qt::ElideRight);

    connect(m_tabs, &QTabWidget::tabCloseRequested, this, [this](int index) { closeTab(index); });
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        Tab *tab = tabAt(index);
        emit currentProjectChanged(tab ? tab->backend : nullptr);
    });
    // Dragging a tab changes what "the tabs that were open" means, in order.
    connect(m_tabs->tabBar(), &QTabBar::tabMoved, this, [this](int from, int to) {
        if (from >= 0 && from < m_open.size() && to >= 0 && to < m_open.size())
            m_open.move(from, to);
        emit openProjectsChanged();
    });

    // The right end of the tab strip: open another project, and the account (docs/ui/03 §2).
    auto *corner = new QWidget(this);
    auto *cornerLayout = new QHBoxLayout(corner);
    cornerLayout->setContentsMargins(0, 0, themeSpace(QStringLiteral("sm")), 0);
    cornerLayout->setSpacing(themeSpace(QStringLiteral("xs")));
    auto *add = new IconButton(QStringLiteral("new-version"), core::L(QStringLiteral("shell.openProject")), corner);
    auto *addMenu = new QMenu(add);
    addMenu->addAction(themeIcon(QStringLiteral("open-folder")), core::L(QStringLiteral("shell.openFolder")), this,
                       &RepositoryTabs::openFolderRequested);
    addMenu->addAction(themeIcon(QStringLiteral("get")), core::L(QStringLiteral("shell.download")), this,
                       &RepositoryTabs::downloadRequested);
    add->setMenu(addMenu);
    add->setPopupMode(QToolButton::InstantPopup);
    cornerLayout->addWidget(add);
    cornerLayout->addWidget(new AccountButton(session, corner));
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
        QPixmap dot(24, 24);
        dot.fill(Qt::transparent);
        if (!version.isEmpty()) {
            QPainter painter(&dot);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            painter.setBrush(TimelineDelegate::laneColor(core::versionColors({version}).value(version)));
            painter.drawEllipse(QRectF(6, 6, 12, 12));
        }
        m_tabs->setTabIcon(i, QIcon(dot));
        m_tabs->setTabToolTip(i, version.isEmpty()
                                     ? core::PathUtils::displayPath(m_open.at(i).root)
                                     : core::PathUtils::displayPath(m_open.at(i).root) + QLatin1Char('\n')
                                           + core::L(QStringLiteral("shell.onVersion"), {{QStringLiteral("version"), version}}));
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

void RepositoryTabs::addTab(const QString &root)
{
    Tab tab;
    tab.root = root;
    tab.backend = m_makeBackend(this);
    if (!tab.backend)
        return;
    tab.page = new RepositoryPage(*tab.backend, m_platform, m_session, m_settings, m_tabs);
    tab.page->setAdvancedMode(m_settings.advancedMode());

    m_open.append(tab);
    const int index = m_tabs->addTab(tab.page, QFileInfo(root).fileName());
    m_tabs->setTabToolTip(index, core::PathUtils::displayPath(root));
    m_tabs->setCurrentIndex(index);

    core::IGitBackend *backend = tab.backend;
    connect(backend->state(), &core::RepositoryState::statusChanged, this, [this, backend] { updateTabVersion(backend); });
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

void RepositoryTabs::updateTabText(int index)
{
    Tab *tab = tabAt(index);
    if (!tab)
        return;
    m_tabs->setTabText(index, QFileInfo(tab->root).fileName());
    m_tabs->setTabToolTip(index, core::PathUtils::displayPath(tab->root));
}

void RepositoryTabs::closeTab(int index)
{
    Tab *tab = tabAt(index);
    if (!tab)
        return;
    // The project is closed properly first: an operation still running belongs to this backend and
    // has to be told, rather than finding its widgets gone.
    tab->backend->closeRepository();
    RepositoryPage *page = tab->page;
    core::IGitBackend *backend = tab->backend;
    m_open.removeAt(index);
    m_tabs->removeTab(index);
    page->deleteLater();
    if (auto *object = dynamic_cast<QObject *>(backend))
        object->deleteLater();

    emit openProjectsChanged();
    if (m_tabs->count() == 0) {
        emit currentProjectChanged(nullptr);
        emit lastTabClosed();
    }
}

void RepositoryTabs::closeCurrent()
{
    closeTab(m_tabs->currentIndex());
}

void RepositoryTabs::restore(const QStringList &roots, int activeIndex)
{
    for (const QString &root : roots) {
        if (QFileInfo(root).isDir())
            openProject(root);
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
    Detached tab = m_open.takeAt(index);
    m_tabs->removeTab(index);
    disconnect(tab.backend->state(), nullptr, this, nullptr);
    tab.page->setParent(nullptr);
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
    m_tabs->insertTab(at, tab.page, QFileInfo(tab.root).fileName());
    m_tabs->setTabToolTip(at, core::PathUtils::displayPath(tab.root));
    m_tabs->setCurrentIndex(at);
    watchTab(tab.backend);
    updateTabVersion(tab.backend);
    emit openProjectsChanged();
    if (tab.backend->state()->isOpen())
        emit projectOpened(tab.root);
    emit currentProjectChanged(tab.backend);
}

void RepositoryTabs::watchTab(core::IGitBackend *backend)
{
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
        emit tearOffRequested(index, QCursor::pos());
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
    for (Tab &tab : m_open)
        tab.page->setAdvancedMode(advanced);
}

void RepositoryTabs::rebuildPages()
{
    for (int i = 0; i < m_open.size(); ++i) {
        Tab &tab = m_open[i];
        RepositoryPage *old = tab.page;
        tab.page = new RepositoryPage(*tab.backend, m_platform, m_session, m_settings, m_tabs);
        tab.page->setAdvancedMode(m_settings.advancedMode());
        const bool wasCurrent = m_tabs->currentIndex() == i;
        m_tabs->removeTab(i);
        m_tabs->insertTab(i, tab.page, QFileInfo(tab.root).fileName());
        m_tabs->setTabToolTip(i, core::PathUtils::displayPath(tab.root));
        if (wasCurrent)
            m_tabs->setCurrentIndex(i);
        old->deleteLater();
    }
}

} // namespace gitease::ui
