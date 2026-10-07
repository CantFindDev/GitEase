#include "ui/pages/ProfilePickerPage.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/PageScale.h"
#include "ui/components/Paint.h"
#include "ui/shell/Profile.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QAbstractButton>
#include <QContextMenuEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

namespace gitease::ui {
namespace {

/// The size the page was drawn for; a bigger window grows it (pageScale).
constexpr QSize kDesignSize(1440, 900);
/// A profile's round picture at the design size, in logical pixels.
constexpr int kPictureSide = 112;
/// The width of one tile at the design size: the picture and room for its name under it.
constexpr int kTileWidth = 168;

/// One profile, or "Add a profile": its picture with the name under it, nothing else on it. Clicking
/// it, Enter or Space chooses it; in Manage profiles its picture dims under a pencil and the same
/// opens Edit profile. Right-click offers Use and Edit… either way.
class ProfileTile final : public QAbstractButton {
public:
    /// A profile's tile; `onEdit` is empty for the Add tile. Deleting is never here: it is in the
    /// profile's own window (Danger zone), after asking.
    /// `kindIcon` is a small muted logo before the second line for a GitHub or GitLab profile; empty for a Workspace.
    ProfileTile(const QString &title, const QString &detail, const QString &name, const QString &email, const QPixmap &picture,
                bool isAdd, std::function<void()> onEdit, QWidget *parent,
                const QString &kindIcon = {})
        : QAbstractButton(parent)
        , m_title(title)
        , m_detail(detail)
        , m_name(name)
        , m_email(email)
        , m_picture(picture)
        , m_kindIcon(kindIcon)
        , m_isAdd(isAdd)
        , m_onEdit(std::move(onEdit))
    {
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setAccessibleName(title);
        setAccessibleDescription(detail);
        connect(&Theme::instance(), &Theme::changed, this, QOverload<>::of(&QWidget::update));
        setScale(1.0);
    }

    /// Manage profiles: the picture dims under a pencil and a click edits the profile.
    void setManaging(bool managing)
    {
        m_managing = managing && !m_isAdd;
        update();
    }
    bool isManaging() const { return m_managing; }

    /// Grows the picture and the words with the page.
    void setScale(double scale)
    {
        m_scale = scale;
        setFixedSize(scaled(kTileWidth, scale), 2 * ringRoom() + scaled(kPictureSide, scale) + scaled(themeSpace(QStringLiteral("md")), scale)
                                                    + 2 * QFontMetrics(scaledFont(QStringLiteral("lg"), scale, true)).height()
                                                    + QFontMetrics(scaledFont(QStringLiteral("sm"), scale)).height());
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const int side = scaled(kPictureSide, m_scale);
        const QRectF pictureArea((width() - side) / 2.0, ringRoom(), side, side);
        // Lit while hovered or reached with the keyboard (not merely focused by an earlier click), so only one tile ever is.
        const bool lit = underMouse() || (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange));
        if (m_isAdd) {
            painter.setPen(QPen(themeColor(lit ? QStringLiteral("color.accent.text") : QStringLiteral("color.line.subtle")),
                                std::max(1.5, 2 * m_scale), Qt::DashLine));
            painter.setBrush(themeColor(lit ? QStringLiteral("color.bg.cardHover") : QStringLiteral("color.bg.card")));
            painter.drawPath(avatarShape(pictureArea.adjusted(1, 1, -1, -1)));
            const int icon = side / 3;
            painter.drawPixmap(QPointF(pictureArea.center().x() - icon / 2.0, pictureArea.center().y() - icon / 2.0),
                               themeIconPixmap(QStringLiteral("add"), icon, lit ? QStringLiteral("color.accent.text") : QStringLiteral("color.text.muted")));
        } else {
            paintAvatar(painter, pictureArea, m_name, m_email, m_picture);
            if (m_managing) {
                // Manage profiles: dimmed under a pencil, as the profile window's own picture is on hover.
                QColor shade = themeColor(QStringLiteral("color.bg.base"));
                shade.setAlphaF(Theme::instance().alpha(QStringLiteral("alpha.pictureShade"), 0.8));
                painter.setPen(Qt::NoPen);
                painter.setBrush(shade);
                painter.drawPath(avatarShape(pictureArea));
                const int icon = side / 4;
                painter.drawPixmap(QPointF(pictureArea.center().x() - icon / 2.0, pictureArea.center().y() - icon / 2.0),
                                   themeIconPixmap(QStringLiteral("rename"), icon, QStringLiteral("color.text.primary")));
            }
            if (lit) {
                // A thin ring a little way out from the picture.
                const qreal ring = ringWidth();
                const qreal gap = ring * 1.5;
                painter.setPen(QPen(themeColor(QStringLiteral("color.text.primary")), ring));
                painter.setBrush(Qt::NoBrush);
                const qreal radius = avatarRadius(side) + gap;
                painter.drawRoundedRect(pictureArea.adjusted(-gap, -gap, gap, gap), radius, radius);
            }
        }
        const QFont titleFont = scaledFont(QStringLiteral("lg"), m_scale, true);
        const QFont detailFont = scaledFont(QStringLiteral("sm"), m_scale);
        const int top = ringRoom() + side + scaled(themeSpace(QStringLiteral("md")), m_scale);
        const QFontMetrics titleMetrics(titleFont);
        painter.setFont(titleFont);
        painter.setPen(themeColor(m_isAdd && !lit ? QStringLiteral("color.text.muted") : QStringLiteral("color.text.primary")));
        painter.drawText(QRect(0, top, width(), titleMetrics.height()), Qt::AlignHCenter | Qt::AlignTop,
                         titleMetrics.elidedText(m_title, Qt::ElideRight, width()));
        if (!m_detail.isEmpty()) {
            painter.setFont(detailFont);
            painter.setPen(themeColor(QStringLiteral("color.text.muted")));
            const QFontMetrics detailMetrics(detailFont);
            const int lineTop = top + titleMetrics.height();
            // A GitHub or GitLab profile's line starts with that site's small muted logo; the two are centred together.
            const int icon = m_kindIcon.isEmpty() ? 0 : detailMetrics.height() * 3 / 4;
            const int iconGap = icon > 0 ? scaled(themeSpace(QStringLiteral("xs")), m_scale) : 0;
            const QString text = detailMetrics.elidedText(m_detail, Qt::ElideRight, width() - icon - iconGap);
            const int textWidth = int(std::ceil(fittingWidth(detailFont, text)));
            const int left = (width() - icon - iconGap - textWidth) / 2;
            if (icon > 0)
                painter.drawPixmap(QPointF(left, lineTop + (detailMetrics.height() - icon) / 2.0),
                                   themeIconPixmap(m_kindIcon, icon, QStringLiteral("color.text.muted")));
            painter.drawText(QRect(left + icon + iconGap, lineTop, textWidth + 1, detailMetrics.height()), Qt::AlignLeft | Qt::AlignTop, text);
        }
    }

    bool event(QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::HoverEnter:
        case QEvent::HoverLeave:
        case QEvent::FocusIn:
        case QEvent::FocusOut:
            update();
            break;
        default:
            break;
        }
        return QAbstractButton::event(event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            click();
            return;
        }
        QAbstractButton::keyPressEvent(event);
    }

    /// Use and Edit… — what the tile does in either mode.
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        if (m_isAdd)
            return;
        QMenu menu(this);
        QAction *open = menu.addAction(themeIcon(QStringLiteral("switch-profile")), core::L(QStringLiteral("profiles.use")));
        QAction *edit = menu.addAction(themeIcon(QStringLiteral("rename")), core::L(QStringLiteral("profiles.edit")));
        const QAction *picked = menu.exec(event->globalPos());
        if (picked == open)
            click();
        else if (picked == edit && m_onEdit)
            m_onEdit();
    }

private:
    /// How thick the ring around a lit picture is: the usual focus ring.
    qreal ringWidth() const { return Theme::instance().size(QStringLiteral("focusRing"), 2) * std::max(1.0, m_scale); }
    /// The room kept above and below the picture so the ring around it is never cut off.
    int ringRoom() const { return int(std::ceil(3 * ringWidth())) + 1; }

    QString m_title;
    QString m_detail;
    QString m_name;
    QString m_email;
    QPixmap m_picture;
    QString m_kindIcon;
    bool m_isAdd;
    std::function<void()> m_onEdit;
    bool m_managing = false;
    double m_scale = 1.0;
};

} // namespace

ProfilePickerPage::ProfilePickerPage(QWidget *parent)
    : QWidget(parent)
    , m_title(new QLabel(this))
    , m_subtitle(new QLabel(this))
    , m_tiles(new QWidget(this))
    , m_rows(new QVBoxLayout(m_tiles))
    , m_back(new PillButton(QString(), PillButton::Variant::Ghost, this))
    , m_manage(new PillButton(QString(), PillButton::Variant::Secondary, this))
    , m_content(new QWidget(this))
{
    m_title->setAlignment(Qt::AlignHCenter);
    m_title->setWordWrap(true);
    m_subtitle->setAlignment(Qt::AlignHCenter);
    m_subtitle->setWordWrap(true);
    m_subtitle->setForegroundRole(QPalette::PlaceholderText);
    m_back->setIconName(QStringLiteral("chevron-left"));
    connect(m_back, &QPushButton::clicked, this, &ProfilePickerPage::backRequested);
    m_rows->setContentsMargins(0, 0, 0, 0);
    m_manage->setIconName(QStringLiteral("rename"));
    connect(m_manage, &QPushButton::clicked, this, [this] { setManaging(!m_managing); });

    // Back stays in the corner; the title, the line under it and the tiles sit together in the middle.
    auto *layout = new QVBoxLayout(m_content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_back, 0, Qt::AlignLeft);
    layout->addStretch(2);
    layout->addWidget(m_title);
    m_titleGap = new QSpacerItem(0, themeSpace(QStringLiteral("sm")), QSizePolicy::Minimum, QSizePolicy::Fixed);
    layout->addSpacerItem(m_titleGap);
    layout->addWidget(m_subtitle);
    m_tilesGap = new QSpacerItem(0, themeSpace(QStringLiteral("xl")) * 2, QSizePolicy::Minimum, QSizePolicy::Fixed);
    layout->addSpacerItem(m_tilesGap);
    layout->addWidget(m_tiles);
    m_manageGap = new QSpacerItem(0, themeSpace(QStringLiteral("xl")) * 2, QSizePolicy::Minimum, QSizePolicy::Fixed);
    layout->addSpacerItem(m_manageGap);
    layout->addWidget(m_manage, 0, Qt::AlignHCenter);
    layout->addStretch(3);

    connect(&core::Localization::instance(), &core::Localization::changed, this, &ProfilePickerPage::applyWording);
    connect(&Profile::instance(), &Profile::profilesChanged, this, &ProfilePickerPage::buildTiles);
    applyWording();
}

void ProfilePickerPage::applyWording()
{
    m_title->setText(core::L(QStringLiteral("profiles.pickerTitle")));
    setManaging(m_managing); // the button's words and the line under the title
    m_back->setText(core::L(QStringLiteral("profiles.back")));
    buildTiles();
}

void ProfilePickerPage::refresh(bool canGoBack)
{
    m_back->setVisible(canGoBack);
    m_managing = false; // every visit starts by choosing
    buildTiles();
    setManaging(false);
    if (!m_tileList.isEmpty())
        m_tileList.first()->setFocus();
}

void ProfilePickerPage::buildTiles()
{
    qDeleteAll(m_tileList);
    m_tileList.clear();
    const Profile &profile = Profile::instance();
    const QString active = profile.activeId();
    for (const app::ProfileRecord &record : profile.profiles()) {
        const QString id = record.id;
        const QString title = record.shownName().isEmpty() ? core::L(QStringLiteral("profiles.unnamed")) : record.shownName();
        const core::ProfileKind kind = profile.kindOf(id);
        QString login = profile.gitHubLoginOf(id);
        if (kind == core::ProfileKind::GitLab) {
            const QList<core::Host> servers = profile.serversOf(id);
            login = servers.isEmpty() ? QString() : profile.gitLabLoginOf(id, servers.first().id());
        }
        const QString detail = !record.label.isEmpty() && !record.name.isEmpty() ? record.name
                               : !login.isEmpty()                                ? QStringLiteral("@") + login
                                                                                 : record.email;
        // Only a single-account profile shows its site; a Workspace is the usual kind and shows nothing extra.
        const QString kindIcon = kind == core::ProfileKind::GitHub   ? QStringLiteral("github")
                                 : kind == core::ProfileKind::GitLab ? QStringLiteral("gitlab")
                                                                     : QString();
        const QString kindName = core::L(kind == core::ProfileKind::GitHub   ? QStringLiteral("profiles.kindGitHub")
                                         : kind == core::ProfileKind::GitLab ? QStringLiteral("profiles.kindGitLab")
                                                                             : QStringLiteral("profiles.kindWorkspace"));
        auto *tile = new ProfileTile(title, detail, record.name, record.email, profile.pictureOf(id), false,
                                     [this, id] {
                                         setManaging(false);
                                         emit editRequested(id);
                                     }, m_tiles, kindIcon);
        tile->setToolTip(id == active ? kindName + QStringLiteral(" · ") + core::L(QStringLiteral("profiles.inUse")) : kindName);
        tile->setManaging(m_managing);
        connect(tile, &QAbstractButton::clicked, this, [this, id] {
            if (m_managing) {
                setManaging(false);
                emit editRequested(id);
            } else {
                emit chosen(id);
            }
        });
        m_tileList.append(tile);
    }
    auto *add = new ProfileTile(core::L(QStringLiteral("profiles.add")), QString(), QString(), QString(), QPixmap(), true, {}, m_tiles);
    add->setToolTip(core::L(QStringLiteral("profiles.addHint")));
    connect(add, &QAbstractButton::clicked, this, &ProfilePickerPage::addRequested);
    m_tileList.append(add);
    for (QWidget *tile : std::as_const(m_tileList))
        static_cast<ProfileTile *>(tile)->setScale(m_scale);
    m_columns = 0;
    m_rows->invalidate();
    placeTiles();
}

void ProfilePickerPage::setManaging(bool managing)
{
    m_managing = managing;
    m_manage->setText(core::L(managing ? QStringLiteral("profiles.manageDone") : QStringLiteral("profiles.manage")));
    m_manage->setIconName(managing ? QStringLiteral("check") : QStringLiteral("rename"));
    m_manage->setToolTip(core::L(managing ? QStringLiteral("profiles.manageDoneHint") : QStringLiteral("profiles.manageHint")));
    m_subtitle->setText(core::L(managing ? QStringLiteral("profiles.manageSubtitle") : QStringLiteral("profiles.pickerSubtitle")));
    for (QWidget *tile : std::as_const(m_tileList))
        static_cast<ProfileTile *>(tile)->setManaging(managing);
}

void ProfilePickerPage::placeTiles()
{
    const int gap = scaled(themeSpace(QStringLiteral("xl")), m_scale);
    const int tile = scaled(kTileWidth, m_scale);
    const int fit = std::max(1, (m_content->width() + gap) / (tile + gap));
    const int columns = std::clamp<int>(int(m_tileList.size()), 1, fit);
    if (columns == m_columns && m_rows->count() > 0)
        return;
    m_columns = columns;
    while (QLayoutItem *row = m_rows->takeAt(0)) {
        if (QLayout *inner = row->layout()) {
            while (QLayoutItem *item = inner->takeAt(0))
                delete item;
        }
        delete row;
    }
    m_rows->setSpacing(gap);
    // Each row is centred on its own, so a last row with fewer tiles stays in the middle too.
    for (int first = 0; first < m_tileList.size(); first += columns) {
        auto *row = new QHBoxLayout;
        row->setSpacing(gap);
        row->addStretch(1);
        for (int i = first; i < std::min<int>(int(m_tileList.size()), first + columns); ++i)
            row->addWidget(m_tileList.at(i));
        row->addStretch(1);
        m_rows->addLayout(row);
    }
}

void ProfilePickerPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const int pad = themeSpace(QStringLiteral("xl"));
    const QRect area = rect().adjusted(pad, pad, -pad, -pad);
    const double scale = pageScale(area.size(), kDesignSize);
    if (std::abs(scale - m_scale) >= 0.01) {
        m_scale = scale;
        m_title->setFont(scaledFont(QStringLiteral("hero"), scale, true));
        m_subtitle->setFont(scaledFont(QStringLiteral("md"), scale));
        m_titleGap->changeSize(0, scaled(themeSpace(QStringLiteral("sm")), scale), QSizePolicy::Minimum, QSizePolicy::Fixed);
        m_tilesGap->changeSize(0, scaled(themeSpace(QStringLiteral("xl")) * 2, scale), QSizePolicy::Minimum, QSizePolicy::Fixed);
        m_manageGap->changeSize(0, scaled(themeSpace(QStringLiteral("xl")) * 2, scale), QSizePolicy::Minimum, QSizePolicy::Fixed);
        m_content->layout()->invalidate();
        for (QWidget *tile : std::as_const(m_tileList))
            static_cast<ProfileTile *>(tile)->setScale(scale);
        m_columns = 0;
    } else if (m_title->font().pointSizeF() != scaledFont(QStringLiteral("hero"), scale, true).pointSizeF()) {
        m_title->setFont(scaledFont(QStringLiteral("hero"), scale, true));
        m_subtitle->setFont(scaledFont(QStringLiteral("md"), scale));
    }
    m_content->setGeometry(area);
    placeTiles();
}

} // namespace gitease::ui
