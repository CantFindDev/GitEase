#include "ui/dialogs/ProfileDialog.h"
#include "ui/widgets/PresenceButton.h"
#include "ui/shell/Profile.h"
#include "ui/pages/WelcomePage.h"
#include "ui/components/PageScale.h"

#include "core/fs/PathUtils.h"
#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/Labels.h"
#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/AccountButton.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QContextMenuEvent>
#include <QMenu>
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
#include <QGridLayout>
#include <QResizeEvent>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

namespace gitease::ui {
namespace {

/// The size both columns were drawn for, in logical pixels; a bigger window grows the whole page
/// by pageScale, words, buttons, cards and gaps alike, rather than only the space around it.
constexpr QSize kDesignSize(1440, 900);
/// The narrowest a recent card gets before the grid drops a column, at the design size.
constexpr int kCardMinWidth = 320;
/// At most this many cards side by side, however wide the window.
constexpr int kMaxCardColumns = 3;
/// The share of the window's width and height kept free at the sides and the top.
constexpr double kSideShare = 0.025;
constexpr double kTopShare = 0.035;
/// The left column, where the ways to start are, at the design size.
constexpr int kStartColumnWidth = 360;

/// One recent project as a card: its name, where it is, when it was last opened, and a ✕ that shows
/// on hover or keyboard focus. Clicking the card, Enter or Space opens it; Delete takes it off the list.
class RecentCard final : public QAbstractButton {
public:
    RecentCard(const app::RecentRepo &project, std::function<void()> remove, std::function<void()> showFolder, QWidget *parent)
        : QAbstractButton(parent)
        , m_forget(new IconButton(QStringLiteral("close"), core::L(QStringLiteral("welcome.removeFromList")), this))
        , m_remove(std::move(remove))
        , m_showFolder(std::move(showFolder))
    {
        const QString name = QFileInfo(project.folder).fileName().isEmpty() ? project.folder : QFileInfo(project.folder).fileName();
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName(name);
        setAccessibleDescription(core::PathUtils::displayPath(project.folder));
        setToolTip(core::PathUtils::displayPath(project.folder));

        auto *icon = new QLabel(this);
        auto *nameLabel = new QLabel(name, this);
        auto *whereLabel = new QLabel(core::PathUtils::shortPath(project.folder), this);
        whereLabel->setForegroundRole(QPalette::PlaceholderText);
        const QString when = project.lastOpened.isValid()
            ? core::L(QStringLiteral("welcome.lastOpened"),
                      {{QStringLiteral("when"), TimelineDelegate::friendlyTime(project.lastOpened, QDateTime::currentDateTime())}})
            : core::L(QStringLiteral("welcome.neverOpened"));
        auto *whenLabel = new QLabel(when, this);
        whenLabel->setForegroundRole(QPalette::PlaceholderText);
        m_icon = icon;
        m_name = nameLabel;
        m_where = whereLabel;
        m_when = whenLabel;
        for (QLabel *label : {icon, nameLabel, whereLabel, whenLabel})
            label->setAttribute(Qt::WA_TransparentForMouseEvents);

        auto *text = new QVBoxLayout;
        text->setSpacing(0);
        text->addWidget(nameLabel);
        text->addWidget(whereLabel);
        text->addWidget(whenLabel);
        auto *layout = new QHBoxLayout(this);
        layout->addWidget(icon);
        layout->addLayout(text, 1);
        layout->addWidget(m_forget, 0, Qt::AlignTop);
        connect(m_forget, &QToolButton::clicked, this, [this] { m_remove(); });
        m_forget->setVisible(false);
        setScale(1.0);
    }

    /// Grows the words, the folder picture and the room around them with the page (pageScale).
    void setScale(double scale)
    {
        m_icon->setPixmap(themeIconPixmap(QStringLiteral("folder"), scaled(Theme::instance().size(QStringLiteral("icon.lg"), 32), scale),
                                          QStringLiteral("color.text.muted")));
        m_name->setFont(scaledFont(QStringLiteral("lg"), scale, true));
        m_where->setFont(scaledFont(QStringLiteral("sm"), scale));
        m_when->setFont(scaledFont(QStringLiteral("sm"), scale));
        const int pad = scaled(themeSpace(QStringLiteral("md")), scale);
        layout()->setContentsMargins(pad, pad, pad, pad);
        layout()->setSpacing(pad);
        updateGeometry();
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

    /// Open, its folder, and the same "take it off the list" as the card's (x).
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        QMenu menu(this);
        QAction *open = menu.addAction(themeIcon(QStringLiteral("folder-open")), core::L(QStringLiteral("welcome.openRecent")));
        QAction *folder = menu.addAction(themeIcon(QStringLiteral("open-folder")), core::L(QStringLiteral("changes.showFolder")));
        menu.addSeparator();
        QAction *forget = menu.addAction(themeIcon(QStringLiteral("close")), core::L(QStringLiteral("welcome.removeFromList")));
        const QAction *chosen = menu.exec(event->globalPos());
        if (chosen == open)
            click();
        else if (chosen == folder)
            m_showFolder();
        else if (chosen == forget)
            m_remove();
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
    std::function<void()> m_showFolder;
    QLabel *m_icon = nullptr;
    QLabel *m_name = nullptr;
    QLabel *m_where = nullptr;
    QLabel *m_when = nullptr;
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
    , m_recentCards(new QGridLayout(m_recentArea))
    , m_empty(new EmptyState(QStringLiteral("open-folder"), QString(), QString(), this))
    , m_content(new QWidget(this))
    , m_startColumn(new QWidget(m_content))
    , m_recentColumn(new QWidget(m_content))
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
    m_account = account;
    m_accountHint->setWordWrap(true);
    m_accountHint->setFont(themeFont(QStringLiteral("sm")));
    m_accountHint->setForegroundRole(QPalette::PlaceholderText);

    auto *start = new QVBoxLayout;
    start->setSpacing(themeSpace(QStringLiteral("sm")));
    start->addWidget(m_title);
    start->addWidget(m_subtitle);
    m_startSpacers.append(new QSpacerItem(0, themeSpace(QStringLiteral("lg")), QSizePolicy::Minimum, QSizePolicy::Fixed));
    start->addSpacerItem(m_startSpacers.last());
    start->addWidget(m_open);
    start->addWidget(m_download);
    start->addWidget(m_dropHint);
    m_startSpacers.append(new QSpacerItem(0, themeSpace(QStringLiteral("lg")), QSizePolicy::Minimum, QSizePolicy::Fixed));
    start->addSpacerItem(m_startSpacers.last());
    start->addWidget(account, 0, Qt::AlignLeft);
    start->addWidget(m_accountHint);
    start->addStretch(1);
    m_you = new PresenceButton(this);
    connect(m_you, &PresenceButton::profileRequested, this, [this, &session] {
        ProfileDialog(session, Profile::instance().activeId(), window()).exec();
    });
    auto *foot = new QVBoxLayout;
    foot->setSpacing(0);
    foot->addWidget(m_you);
    foot->addWidget(m_guide, 0, Qt::AlignLeft);
    start->addLayout(foot);
    m_startColumn->setLayout(start);
    m_startColumn->setFixedWidth(kStartColumnWidth);

    m_recentCards->setContentsMargins(0, 0, 0, 0);
    m_recentCards->setSpacing(themeSpace(QStringLiteral("sm")));
    m_recentCards->setAlignment(Qt::AlignTop);
    m_recentArea->setAutoFillBackground(false);
    auto *scroll = new QScrollArea(this);
    scroll->setWidget(m_recentArea);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->viewport()->setAutoFillBackground(false);
    auto *recent = new QVBoxLayout(m_recentColumn);
    recent->setContentsMargins(0, 0, 0, 0);
    recent->setSpacing(themeSpace(QStringLiteral("sm")));
    recent->addWidget(m_recentTitle);
    recent->addWidget(scroll, 1);
    recent->addWidget(m_empty, 1);

    const int pad = themeSpace(QStringLiteral("xl"));
    auto *columns = new QHBoxLayout(m_content);
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(pad * 2);
    columns->addWidget(m_startColumn);
    columns->addWidget(m_recentColumn, 1);

    setMinimumSize(m_content->minimumSizeHint().grownBy(margins()));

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
    qDeleteAll(m_cards);
    m_cards.clear();
    for (const app::RecentRepo &project : projects) {
        const QString folder = project.folder;
        auto *card = new RecentCard(project, [this, folder] { emit recentProjectRemoved(folder); },
                                    [this, folder] { emit recentProjectShowFolder(folder); }, m_recentArea);
        connect(card, &QAbstractButton::clicked, this, [this, folder] { emit recentProjectChosen(folder); });
        card->setScale(m_scale);
        m_cards.append(card);
    }
    m_cardColumns = 0;
    placeCards();
    const bool any = !projects.isEmpty();
    m_recentTitle->setVisible(any);
    m_recentArea->parentWidget()->parentWidget()->setVisible(any);
    m_empty->setVisible(!any);
}

void WelcomePage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const QMargins base = margins();
    const QMargins room(std::max(base.left(), int(width() * kSideShare)), std::max(base.top(), int(height() * kTopShare)),
                        std::max(base.right(), int(width() * kSideShare)), base.bottom());
    const QRect area = rect().marginsRemoved(room);
    applyScale(pageScale(area.size(), kDesignSize));
    m_content->setGeometry(area);
    placeCards();
}

void WelcomePage::placeCards()
{
    const int gap = m_recentCards->spacing();
    const int available = m_content->width() - m_startColumn->width() - m_content->layout()->spacing();
    const int columns = std::clamp((available + gap) / (scaled(kCardMinWidth, m_scale) + gap), 1, kMaxCardColumns);
    if (columns == m_cardColumns && m_recentCards->count() == m_cards.size())
        return;
    m_cardColumns = columns;
    while (m_recentCards->count() > 0)
        delete m_recentCards->takeAt(0);
    for (int i = 0; i < m_cards.size(); ++i)
        m_recentCards->addWidget(m_cards.at(i), i / columns, i % columns);
    for (int column = 0; column < kMaxCardColumns; ++column)
        m_recentCards->setColumnStretch(column, column < columns ? 1 : 0);
}

void WelcomePage::applyScale(double scale)
{
    if (std::abs(scale - m_scale) < 0.01 && m_scaledOnce)
        return;
    m_scale = scale;
    m_scaledOnce = true;
    m_title->setFont(scaledFont(QStringLiteral("hero"), scale, true));
    m_subtitle->setFont(scaledFont(QStringLiteral("md"), scale));
    for (PillButton *button : {m_open, m_download, m_guide}) {
        button->setFont(scaledFont(QStringLiteral("md"), scale, button == m_open));
        button->setIconPixels(scaled(Theme::instance().size(QStringLiteral("icon.sm"), 16), scale));
        button->setMinimumHeight(scaled(Theme::instance().size(QStringLiteral("control"), 28) + 4, scale));
    }
    for (QWidget *small : {static_cast<QWidget *>(m_dropHint), static_cast<QWidget *>(m_accountHint)})
        small->setFont(scaledFont(QStringLiteral("sm"), scale));
    m_account->setFont(scaledFont(QStringLiteral("md"), scale));
    if (m_you) {
        m_you->setFont(scaledFont(QStringLiteral("md"), scale, true));
        const int icon = scaled(Theme::instance().size(QStringLiteral("icon.sm"), 16), scale);
        m_you->lineUpWith(themeSpace(QStringLiteral("md")), icon, themeSpace(QStringLiteral("md")) + icon + themeSpace(QStringLiteral("sm")));
    }
    m_recentTitle->setFont(scaledFont(QStringLiteral("sm"), scale, true));
    m_startColumn->setFixedWidth(scaled(kStartColumnWidth, scale));
    const int gap = scaled(themeSpace(QStringLiteral("sm")), scale);
    m_startColumn->layout()->setSpacing(gap);
    m_recentColumn->layout()->setSpacing(gap);
    m_recentCards->setSpacing(gap);
    m_content->layout()->setSpacing(scaled(themeSpace(QStringLiteral("xl")) * 3 / 2, scale));
    for (QSpacerItem *spacer : m_startSpacers)
        spacer->changeSize(0, scaled(themeSpace(QStringLiteral("lg")), scale), QSizePolicy::Minimum, QSizePolicy::Fixed);
    m_startColumn->layout()->invalidate();
    for (QWidget *card : std::as_const(m_cards))
        static_cast<RecentCard *>(card)->setScale(scale);
}

QMargins WelcomePage::margins()
{
    const int pad = themeSpace(QStringLiteral("xl"));
    return {pad, pad, pad, pad};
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
