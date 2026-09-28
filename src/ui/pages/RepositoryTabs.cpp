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

#include <QFileInfo>
#include <QHBoxLayout>
#include <QMenu>
#include <QPainter>
#include <QTabBar>
#include <QTabWidget>
#include <QVBoxLayout>

namespace gitease::ui {

RepositoryTabs::RepositoryTabs(BackendFactory makeBackend, const platform::IPlatform &platform,
                               GitHubSession &session, app::AppSettings &settings, QWidget *parent)
    : QWidget(parent)
    , m_makeBackend(std::move(makeBackend))
    , m_platform(platform)
    , m_session(session)
    , m_settings(settings)
    , m_tabs(new QTabWidget(this))
{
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

void RepositoryTabs::applyLayout(int preset)
{
    for (Tab &tab : m_open) {
        tab.page->applyLayout(RepositoryPage::Layout(preset));
        tab.page->saveLayout();
    }
}

void RepositoryTabs::resetLayout()
{
    for (Tab &tab : m_open)
        tab.page->resetLayout();
}

int RepositoryTabs::currentLayout() const
{
    const int index = m_tabs->currentIndex();
    return index >= 0 && index < m_open.size() ? int(m_open.at(index).page->layout()) : 0;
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
