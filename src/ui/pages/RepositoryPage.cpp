#include "ui/pages/RepositoryPage.h"

#include "core/fs/PathUtils.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "ui/views/ChangesView.h"
#include "ui/views/TimelineView.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace gitease::ui {

RepositoryPage::RepositoryPage(core::IGitBackend &backend, const platform::IPlatform &platform, QWidget *parent)
    : QWidget(parent)
    , m_state(*backend.state())
    , m_projectName(new QLabel(this))
    , m_projectPath(new QLabel(this))
    , m_tabs(new QTabWidget(this))
    , m_changes(new ChangesView(backend, platform, m_tabs))
    , m_timeline(new TimelineView(backend, platform, m_tabs))
{
    QFont nameFont = m_projectName->font();
    nameFont.setBold(true);
    nameFont.setPointSizeF(nameFont.pointSizeF() * 1.5);
    m_projectName->setFont(nameFont);
    m_projectPath->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_projectPath->setForegroundRole(QPalette::PlaceholderText);

    auto *showFolder = new QPushButton(tr("Show in folder"), this);
    connect(showFolder, &QPushButton::clicked, this,
            [this, &platform] { platform.revealInFileManager(m_state.root()); });

    auto *headerText = new QVBoxLayout;
    headerText->addWidget(m_projectName);
    headerText->addWidget(m_projectPath);
    auto *header = new QHBoxLayout;
    header->addLayout(headerText, 1);
    header->addWidget(showFolder, 0, Qt::AlignTop);

    m_tabs->setDocumentMode(true);
    m_tabs->addTab(m_changes, QString());
    m_tabs->addTab(m_timeline, tr("Timeline"));
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        m_timeline->setActive(m_tabs->widget(index) == m_timeline);
    });

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(header);
    layout->addWidget(m_tabs, 1);

    connect(&m_state, &core::RepositoryState::opened, this, &RepositoryPage::onOpened);
    connect(&m_state, &core::RepositoryState::statusChanged, this, &RepositoryPage::updateTabTitles);
    onOpened();
}

void RepositoryPage::onOpened()
{
    const QString root = m_state.root();
    m_projectName->setText(QFileInfo(root).fileName());
    m_projectPath->setText(core::PathUtils::displayPath(root));
    m_tabs->setCurrentWidget(m_changes);
    updateTabTitles();
}

void RepositoryPage::updateTabTitles()
{
    const qsizetype count = m_state.status().files.size();
    m_tabs->setTabText(m_tabs->indexOf(m_changes), count > 0 ? tr("Changes (%1)").arg(count) : tr("Changes"));
}

} // namespace gitease::ui
