#include "ui/pages/WelcomePage.h"

#include "core/fs/PathUtils.h"
#include "core/i18n/Localization.h"
#include "ui/widgets/AccountButton.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QHBoxLayout>
#include <QMimeData>
#include <QToolButton>
#include <QUrl>
#include <QDateTime>
#include <QVBoxLayout>

namespace gitease::ui {

WelcomePage::WelcomePage(GitHubSession &session, QWidget *parent)
    : QWidget(parent)
    , m_title(new QLabel(this))
    , m_subtitle(new QLabel(this))
    , m_open(new QPushButton(this))
    , m_download(new QPushButton(this))
    , m_accountHint(new QLabel(this))
    , m_guide(new QPushButton(this))
    , m_dropHint(new QLabel(this))
    , m_recentList(new QListWidget(this))
    , m_recentTitle(new QLabel(this))
{
    QFont titleFont = themeFont(QStringLiteral("hero"));
    titleFont.setBold(true);
    m_title->setFont(titleFont);

    m_subtitle->setWordWrap(true);

    m_open->setDefault(true);
    m_open->setIcon(themeIcon(QStringLiteral("open-folder")));
    m_download->setIcon(themeIcon(QStringLiteral("get")));
    m_guide->setIcon(themeIcon(QStringLiteral("help")));
    m_guide->setFlat(true);
    connect(m_open, &QPushButton::clicked, this, &WelcomePage::openFolderRequested);
    connect(m_download, &QPushButton::clicked, this, &WelcomePage::downloadRequested);
    connect(m_guide, &QPushButton::clicked, this, &WelcomePage::guideRequested);

    m_dropHint->setForegroundRole(QPalette::PlaceholderText);
    m_dropHint->setWordWrap(true);
    setAcceptDrops(true);

    auto *account = new AccountButton(session, this);
    m_accountHint->setWordWrap(true);
    m_accountHint->setForegroundRole(QPalette::PlaceholderText);

    QFont sectionFont = m_recentTitle->font();
    sectionFont.setBold(true);
    m_recentTitle->setFont(sectionFont);

    m_recentList->setSelectionMode(QAbstractItemView::SingleSelection);
    const auto choose = [this](QListWidgetItem *item) {
        emit recentProjectChosen(item->data(Qt::UserRole).toString());
    };
    connect(m_recentList, &QListWidget::itemActivated, this, choose);
    connect(m_recentList, &QListWidget::itemClicked, this, choose);

    auto *column = new QVBoxLayout;
    column->addWidget(m_title);
    column->addWidget(m_subtitle);
    column->addSpacing(16);
    auto *startButtons = new QHBoxLayout;
    startButtons->addWidget(m_open);
    startButtons->addWidget(m_download);
    startButtons->addStretch();
    startButtons->addWidget(m_guide);
    column->addLayout(startButtons);
    column->addWidget(m_dropHint);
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
    m_guide->setText(core::L(QStringLiteral("welcome.guide")));
    m_guide->setToolTip(core::L(QStringLiteral("welcome.guideHint")));
    m_dropHint->setText(core::L(QStringLiteral("welcome.dropHint")));
    m_recentTitle->setText(core::L(QStringLiteral("welcome.recent")));
    setRecentProjects(m_recent); // the rows carry sentences of their own

    // The buttons are sized from their own text, so this has to follow it.
    m_open->setMinimumHeight(m_open->sizeHint().height() * 3 / 2);
    m_open->setMinimumWidth(m_open->sizeHint().width() + 4 * m_open->fontMetrics().averageCharWidth());
    m_download->setMinimumHeight(m_open->minimumHeight());
}

void WelcomePage::setRecentProjects(const QList<app::RecentRepo> &projects)
{
    m_recent = projects;
    m_recentList->clear();
    for (const app::RecentRepo &project : projects) {
        auto *item = new QListWidgetItem(m_recentList);
        item->setData(Qt::UserRole, project.folder);
        QWidget *row = buildRecentRow(project);
        item->setSizeHint(row->sizeHint());
        m_recentList->setItemWidget(item, row);
    }
    m_recentTitle->setVisible(!projects.isEmpty());
    m_recentList->setVisible(!projects.isEmpty());
}

QWidget *WelcomePage::buildRecentRow(const app::RecentRepo &project)
{
    auto *row = new QWidget(m_recentList);
    const QString name = QFileInfo(project.folder).fileName();

    auto *nameLabel = new QLabel(name.isEmpty() ? project.folder : name, row);
    QFont nameFont = themeFont(QStringLiteral("lg"));
    nameFont.setBold(true);
    nameLabel->setFont(nameFont);

    // Where it is, shortened: the middle of a path is not what tells two projects apart.
    auto *whereLabel = new QLabel(core::PathUtils::shortPath(project.folder), row);
    whereLabel->setFont(themeFont(QStringLiteral("sm")));
    whereLabel->setForegroundRole(QPalette::PlaceholderText);
    whereLabel->setToolTip(core::PathUtils::displayPath(project.folder));

    const QString when = project.lastOpened.isValid()
        ? core::L(QStringLiteral("welcome.lastOpened"),
                  {{QStringLiteral("when"), TimelineDelegate::friendlyTime(project.lastOpened,
                                                                          QDateTime::currentDateTime())}})
        : core::L(QStringLiteral("welcome.neverOpened"));
    auto *whenLabel = new QLabel(when, row);
    whenLabel->setFont(themeFont(QStringLiteral("sm")));
    whenLabel->setForegroundRole(QPalette::PlaceholderText);

    auto *forget = new QToolButton(row);
    forget->setIcon(themeIcon(QStringLiteral("close")));
    forget->setAutoRaise(true);
    forget->setToolTip(core::L(QStringLiteral("welcome.removeFromList")));
    forget->setAccessibleName(core::L(QStringLiteral("welcome.removeFromList")));
    const QString folder = project.folder;
    connect(forget, &QToolButton::clicked, this, [this, folder] { emit recentProjectRemoved(folder); });

    auto *icon = new QLabel(row);
    icon->setPixmap(themeIconPixmap(QStringLiteral("folder"),
                                    themeFont(QStringLiteral("title")).pointSize() * 2));

    auto *text = new QVBoxLayout;
    text->setSpacing(0);
    text->addWidget(nameLabel);
    text->addWidget(whereLabel);

    auto *layout = new QHBoxLayout(row);
    const int pad = themeSpace(QStringLiteral("sm"));
    layout->setContentsMargins(pad, pad, pad, pad);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
    layout->addWidget(icon);
    layout->addLayout(text, 1);
    layout->addWidget(whenLabel);
    layout->addWidget(forget);
    return row;
}

void WelcomePage::dragEnterEvent(QDragEnterEvent *event)
{
    // Only a folder: a file dropped here would have nothing to open.
    const QList<QUrl> urls = event->mimeData()->urls();
    if (urls.size() == 1 && QFileInfo(urls.first().toLocalFile()).isDir())
        event->acceptProposedAction();
}

void WelcomePage::dropEvent(QDropEvent *event)
{
    const QList<QUrl> urls = event->mimeData()->urls();
    if (urls.isEmpty())
        return;
    const QString folder = urls.first().toLocalFile();
    if (QFileInfo(folder).isDir()) {
        event->acceptProposedAction();
        emit folderDropped(folder);
    }
}

} // namespace gitease::ui
