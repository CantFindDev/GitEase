#include "ui/pages/WelcomePage.h"

#include "core/fs/PathUtils.h"
#include "core/i18n/Localization.h"
#include "ui/widgets/AccountButton.h"
#include "ui/theme/Theme.h"

#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

namespace gitease::ui {

WelcomePage::WelcomePage(GitHubSession &session, QWidget *parent)
    : QWidget(parent)
    , m_title(new QLabel(this))
    , m_subtitle(new QLabel(this))
    , m_open(new QPushButton(this))
    , m_download(new QPushButton(this))
    , m_accountHint(new QLabel(this))
    , m_recentList(new QListWidget(this))
    , m_recentTitle(new QLabel(this))
{
    QFont titleFont = themeFont(QStringLiteral("hero"));
    titleFont.setBold(true);
    m_title->setFont(titleFont);

    m_subtitle->setWordWrap(true);

    m_open->setDefault(true);
    connect(m_open, &QPushButton::clicked, this, &WelcomePage::openFolderRequested);
    connect(m_download, &QPushButton::clicked, this, &WelcomePage::downloadRequested);

    auto *account = new AccountButton(session, this);
    m_accountHint->setWordWrap(true);
    m_accountHint->setForegroundRole(QPalette::PlaceholderText);

    QFont sectionFont = m_recentTitle->font();
    sectionFont.setBold(true);
    m_recentTitle->setFont(sectionFont);

    m_recentList->setUniformItemSizes(true);
    const auto choose = [this](QListWidgetItem *item) {
        emit recentProjectChosen(item->data(Qt::UserRole).toString());
    };
    connect(m_recentList, &QListWidget::itemActivated, this, choose);

    auto *column = new QVBoxLayout;
    column->addWidget(m_title);
    column->addWidget(m_subtitle);
    column->addSpacing(16);
    auto *startButtons = new QHBoxLayout;
    startButtons->addWidget(m_open);
    startButtons->addWidget(m_download);
    startButtons->addStretch();
    column->addLayout(startButtons);
    column->addSpacing(12);
    auto *accountRow = new QHBoxLayout;
    accountRow->addWidget(account);
    accountRow->addWidget(m_accountHint, 1);
    column->addLayout(accountRow);
    column->addSpacing(24);
    column->addWidget(m_recentTitle);
    column->addWidget(m_recentList, 10);
    column->addStretch(1); // keeps content at the top when there are no recent projects

    auto *outer = new QHBoxLayout(this);
    outer->addStretch(1);
    outer->addLayout(column, 3);
    outer->addStretch(1);
    const int pad = themeSpace(QStringLiteral("xl"));
    outer->setContentsMargins(pad, pad, pad, pad);

    // Debug builds reload the wording files as they are edited; re-read every string when they do.
    connect(&core::Localization::instance(), &core::Localization::changed, this,
            &WelcomePage::applyWording);
    applyWording();
    setRecentProjects({});
}

void WelcomePage::applyWording()
{
    m_title->setText(core::L(QStringLiteral("welcome.title")));
    m_subtitle->setText(core::L(QStringLiteral("welcome.subtitle")));
    m_open->setText(core::L(QStringLiteral("welcome.open")));
    // The host name is a parameter so another platform needs no new sentence (docs/02).
    m_download->setText(core::L(QStringLiteral("welcome.download"), {{QStringLiteral("host"), QString(kHostName)}}));
    m_download->setToolTip(core::L(QStringLiteral("welcome.downloadHint")));
    m_accountHint->setText(core::L(QStringLiteral("welcome.accountHint")));
    m_recentTitle->setText(core::L(QStringLiteral("welcome.recent")));

    // The buttons are sized from their own text, so this has to follow it.
    m_open->setMinimumHeight(m_open->sizeHint().height() * 3 / 2);
    m_open->setMinimumWidth(m_open->sizeHint().width() + 4 * m_open->fontMetrics().averageCharWidth());
    m_download->setMinimumHeight(m_open->minimumHeight());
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
