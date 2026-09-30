#include "ui/pages/WelcomePage.h"

#include "core/fs/PathUtils.h"
#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/Labels.h"
#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/AccountButton.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QAbstractButton>
#include <QDateTime>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMimeData>
#include <QPainter>
#include <QScrollArea>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>

namespace gitease::ui {
namespace {

/// The width of the left column, where the ways to start are, in logical pixels.
constexpr int kStartColumnWidth = 360;
/// The widest the recent cards get, so a maximised window does not stretch them across the screen.
constexpr int kRecentColumnMaxWidth = 760;

/// One recent project as a card: its name, where it is, when it was last opened, and a ✕ that shows
/// on hover or keyboard focus. Clicking the card, Enter or Space opens it; Delete takes it off the list.
class RecentCard final : public QAbstractButton {
public:
    RecentCard(const app::RecentRepo &project, std::function<void()> remove, QWidget *parent)
        : QAbstractButton(parent)
        , m_forget(new IconButton(QStringLiteral("close"), core::L(QStringLiteral("welcome.removeFromList")), this))
        , m_remove(std::move(remove))
    {
        const QString name = QFileInfo(project.folder).fileName().isEmpty() ? project.folder : QFileInfo(project.folder).fileName();
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName(name);
        setAccessibleDescription(core::PathUtils::displayPath(project.folder));
        setToolTip(core::PathUtils::displayPath(project.folder));

        auto *icon = new QLabel(this);
        icon->setPixmap(themeIconPixmap(QStringLiteral("folder"), Theme::instance().size(QStringLiteral("icon.lg"), 32),
                                        QStringLiteral("color.text.muted")));
        auto *nameLabel = new QLabel(name, this);
        QFont nameFont = themeFont(QStringLiteral("lg"));
        nameFont.setBold(true);
        nameLabel->setFont(nameFont);
        auto *whereLabel = new QLabel(core::PathUtils::shortPath(project.folder), this);
        whereLabel->setFont(themeFont(QStringLiteral("sm")));
        whereLabel->setForegroundRole(QPalette::PlaceholderText);
        const QString when = project.lastOpened.isValid()
            ? core::L(QStringLiteral("welcome.lastOpened"),
                      {{QStringLiteral("when"), TimelineDelegate::friendlyTime(project.lastOpened, QDateTime::currentDateTime())}})
            : core::L(QStringLiteral("welcome.neverOpened"));
        auto *whenLabel = new QLabel(when, this);
        whenLabel->setFont(themeFont(QStringLiteral("sm")));
        whenLabel->setForegroundRole(QPalette::PlaceholderText);
        for (QLabel *label : {icon, nameLabel, whereLabel, whenLabel})
            label->setAttribute(Qt::WA_TransparentForMouseEvents);

        auto *text = new QVBoxLayout;
        text->setSpacing(0);
        text->addWidget(nameLabel);
        text->addWidget(whereLabel);
        text->addWidget(whenLabel);
        auto *layout = new QHBoxLayout(this);
        const int pad = themeSpace(QStringLiteral("md"));
        layout->setContentsMargins(pad, pad, pad, pad);
        layout->setSpacing(themeSpace(QStringLiteral("md")));
        layout->addWidget(icon);
        layout->addLayout(text, 1);
        layout->addWidget(m_forget, 0, Qt::AlignTop);
        connect(m_forget, &QToolButton::clicked, this, [this] { m_remove(); });
        m_forget->setVisible(false);
    }

    QSize sizeHint() const override { return layout()->sizeHint(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        CardStyle style;
        style.radiusToken = QStringLiteral("lg");
        style.outlined = true;
        style.hovered = underMouse();
        paintCard(painter, QRectF(rect()), style);
        if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange))
            paintFocusRing(painter, QRectF(rect()), Theme::instance().radius(QStringLiteral("lg")));
    }

    void enterEvent(QEnterEvent *event) override
    {
        QAbstractButton::enterEvent(event);
        showForget();
    }

    void leaveEvent(QEvent *event) override
    {
        QAbstractButton::leaveEvent(event);
        showForget();
    }

    void focusInEvent(QFocusEvent *event) override
    {
        QAbstractButton::focusInEvent(event);
        showForget();
    }

    void focusOutEvent(QFocusEvent *event) override
    {
        QAbstractButton::focusOutEvent(event);
        showForget();
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Delete) {
            m_remove();
            return;
        }
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            click();
            return;
        }
        QAbstractButton::keyPressEvent(event);
    }

private:
    /// The ✕ shows while the card is hovered or has the keyboard, so it can be reached both ways.
    void showForget()
    {
        m_forget->setVisible(underMouse() || hasFocus() || m_forget->hasFocus());
        update();
    }

    IconButton *m_forget;
    std::function<void()> m_remove;
};

} // namespace

WelcomePage::WelcomePage(GitHubSession &session, QWidget *parent)
    : QWidget(parent)
    , m_title(new QLabel(this))
    , m_subtitle(new QLabel(this))
    , m_open(new PillButton(QString(), PillButton::Variant::Primary, this))
    , m_download(new PillButton(QString(), PillButton::Variant::Secondary, this))
    , m_accountHint(new QLabel(this))
    , m_guide(new PillButton(QString(), PillButton::Variant::Ghost, this))
    , m_dropHint(new QLabel(this))
    , m_recentTitle(new SectionLabel(QString(), this))
    , m_recentArea(new QWidget(this))
    , m_recentCards(new QVBoxLayout(m_recentArea))
    , m_empty(new EmptyState(QStringLiteral("open-folder"), QString(), QString(), this))
{
    QFont titleFont = themeFont(QStringLiteral("hero"));
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    m_title->setWordWrap(true);
    m_subtitle->setWordWrap(true);
    m_subtitle->setForegroundRole(QPalette::PlaceholderText);

    m_open->setIconName(QStringLiteral("open-folder"));
    m_download->setIconName(QStringLiteral("get"));
    m_guide->setIconName(QStringLiteral("help"));
    m_open->setDefault(true);
    connect(m_open, &QPushButton::clicked, this, &WelcomePage::openFolderRequested);
    connect(m_download, &QPushButton::clicked, this, &WelcomePage::downloadRequested);
    connect(m_guide, &QPushButton::clicked, this, &WelcomePage::guideRequested);

    m_dropHint->setForegroundRole(QPalette::PlaceholderText);
    m_dropHint->setWordWrap(true);
    m_dropHint->setFont(themeFont(QStringLiteral("sm")));
    setAcceptDrops(true);

    auto *account = new AccountButton(session, this);
    m_accountHint->setWordWrap(true);
    m_accountHint->setFont(themeFont(QStringLiteral("sm")));
    m_accountHint->setForegroundRole(QPalette::PlaceholderText);

    auto *start = new QVBoxLayout;
    start->setSpacing(themeSpace(QStringLiteral("sm")));
    start->addWidget(m_title);
    start->addWidget(m_subtitle);
    start->addSpacing(themeSpace(QStringLiteral("lg")));
    start->addWidget(m_open);
    start->addWidget(m_download);
    start->addWidget(m_dropHint);
    start->addSpacing(themeSpace(QStringLiteral("lg")));
    start->addWidget(account, 0, Qt::AlignLeft);
    start->addWidget(m_accountHint);
    start->addStretch(1);
    start->addWidget(m_guide, 0, Qt::AlignLeft);
    auto *startColumn = new QWidget(this);
    startColumn->setLayout(start);
    startColumn->setFixedWidth(kStartColumnWidth);

    m_recentCards->setContentsMargins(0, 0, 0, 0);
    m_recentCards->setSpacing(themeSpace(QStringLiteral("sm")));
    m_recentArea->setAutoFillBackground(false);
    auto *scroll = new QScrollArea(this);
    scroll->setWidget(m_recentArea);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->viewport()->setAutoFillBackground(false);
    auto *recentColumn = new QWidget(this);
    recentColumn->setMaximumWidth(kRecentColumnMaxWidth);
    auto *recent = new QVBoxLayout(recentColumn);
    recent->setContentsMargins(0, 0, 0, 0);
    recent->setSpacing(themeSpace(QStringLiteral("sm")));
    recent->addWidget(m_recentTitle);
    recent->addWidget(scroll, 1);
    recent->addWidget(m_empty, 1);

    auto *outer = new QHBoxLayout(this);
    const int pad = themeSpace(QStringLiteral("xl"));
    outer->setContentsMargins(pad * 2, pad * 2, pad * 2, pad);
    outer->setSpacing(pad * 2);
    outer->addWidget(startColumn);
    outer->addWidget(recentColumn, 1);
    outer->addStretch(0);

    connect(&core::Localization::instance(), &core::Localization::changed, this, &WelcomePage::applyWording);
    applyWording();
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
    m_recentTitle->setText(core::L(QStringLiteral("welcome.recentLabel")));
    m_empty->setText(core::L(QStringLiteral("welcome.emptyTitle")), core::L(QStringLiteral("welcome.dropHint")));
    setRecentProjects(m_recent);
}

void WelcomePage::setRecentProjects(const QList<app::RecentRepo> &projects)
{
    m_recent = projects;
    while (QLayoutItem *item = m_recentCards->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    for (const app::RecentRepo &project : projects) {
        const QString folder = project.folder;
        auto *card = new RecentCard(project, [this, folder] { emit recentProjectRemoved(folder); }, m_recentArea);
        connect(card, &QAbstractButton::clicked, this, [this, folder] { emit recentProjectChosen(folder); });
        m_recentCards->addWidget(card);
    }
    m_recentCards->addStretch(1);
    const bool any = !projects.isEmpty();
    m_recentTitle->setVisible(any);
    m_recentArea->parentWidget()->parentWidget()->setVisible(any);
    m_empty->setVisible(!any);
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
