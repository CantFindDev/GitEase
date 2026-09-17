#include "ui/pages/WelcomePage.h"

#include "core/fs/PathUtils.h"
#include "ui/widgets/AccountButton.h"

#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

namespace gitease::ui {

WelcomePage::WelcomePage(GitHubSession &session, QWidget *parent)
    : QWidget(parent)
    , m_recentList(new QListWidget(this))
    , m_recentTitle(new QLabel(tr("Recent projects"), this))
{
    auto *title = new QLabel(tr("Welcome to GitEase"), this);
    QFont titleFont = title->font();
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.8);
    titleFont.setBold(true);
    title->setFont(titleFont);

    auto *subtitle = new QLabel(
        tr("Keep snapshots of your work and share it with your team, without the tech talk."), this);
    subtitle->setWordWrap(true);

    auto *openButton = new QPushButton(tr("Open a project folder…"), this);
    openButton->setDefault(true);
    openButton->setMinimumHeight(openButton->sizeHint().height() * 3 / 2);
    openButton->setMinimumWidth(openButton->sizeHint().width() + 4 * openButton->fontMetrics().averageCharWidth());
    connect(openButton, &QPushButton::clicked, this, &WelcomePage::openFolderRequested);

    auto *downloadButton = new QPushButton(tr("Download a project from GitHub…"), this);
    downloadButton->setMinimumHeight(openButton->minimumHeight());
    downloadButton->setToolTip(tr("Get a copy of a project that is online, for example one a teammate shared."));
    connect(downloadButton, &QPushButton::clicked, this, &WelcomePage::downloadRequested);

    auto *account = new AccountButton(session, this);
    auto *accountHint = new QLabel(tr("Signing in lets you put projects online and work with your team."), this);
    accountHint->setWordWrap(true);
    accountHint->setForegroundRole(QPalette::PlaceholderText);

    QFont sectionFont = m_recentTitle->font();
    sectionFont.setBold(true);
    m_recentTitle->setFont(sectionFont);

    m_recentList->setUniformItemSizes(true);
    const auto choose = [this](QListWidgetItem *item) {
        emit recentProjectChosen(item->data(Qt::UserRole).toString());
    };
    connect(m_recentList, &QListWidget::itemActivated, this, choose);

    auto *column = new QVBoxLayout;
    column->addWidget(title);
    column->addWidget(subtitle);
    column->addSpacing(16);
    auto *startButtons = new QHBoxLayout;
    startButtons->addWidget(openButton);
    startButtons->addWidget(downloadButton);
    startButtons->addStretch();
    column->addLayout(startButtons);
    column->addSpacing(12);
    auto *accountRow = new QHBoxLayout;
    accountRow->addWidget(account);
    accountRow->addWidget(accountHint, 1);
    column->addLayout(accountRow);
    column->addSpacing(24);
    column->addWidget(m_recentTitle);
    column->addWidget(m_recentList, 10);
    column->addStretch(1); // keeps content at the top when there are no recent projects

    auto *outer = new QHBoxLayout(this);
    outer->addStretch(1);
    outer->addLayout(column, 3);
    outer->addStretch(1);
    outer->setContentsMargins(24, 32, 24, 24);

    setRecentProjects({});
}

void WelcomePage::setRecentProjects(const QStringList &folders)
{
    m_recentList->clear();
    for (const QString &folder : folders) {
        const QString name = QFileInfo(folder).fileName();
        auto *item = new QListWidgetItem(
            QStringLiteral("%1\n%2").arg(name.isEmpty() ? folder : name, core::PathUtils::displayPath(folder)),
            m_recentList);
        item->setData(Qt::UserRole, folder);
        item->setToolTip(core::PathUtils::displayPath(folder));
    }
    m_recentTitle->setVisible(!folders.isEmpty());
    m_recentList->setVisible(!folders.isEmpty());
}

} // namespace gitease::ui
