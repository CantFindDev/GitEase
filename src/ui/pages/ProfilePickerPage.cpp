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

/// One profile, or "Add a profile": a big round picture with the name under it. Clicking it, Enter
/// or Space chooses it. A profile tile shows a pencil and, unless it's in use, a ✕ while hovered or
/// focused, and offers the same on right-click.
class ProfileTile final : public QAbstractButton {
public:
    /// A profile's tile; `onEdit` / `onDelete` may be empty (the Add tile, the profile in use).
    /// `kindIcon` is the badge on the picture saying what kind of profile it is; empty for none.
    ProfileTile(const QString &title, const QString &detail, const QString &name, const QString &email, const QPixmap &picture,
                bool isAdd, std::function<void()> onEdit, std::function<void()> onDelete, QWidget *parent,
                const QString &kindIcon = {})
        : QAbstractButton(parent)
        , m_kindIcon(kindIcon)
        , m_title(title)
        , m_detail(detail)
        , m_name(name)
        , m_email(email)
        , m_picture(picture)
        , m_isAdd(isAdd)
        , m_onEdit(std::move(onEdit))
        , m_onDelete(std::move(onDelete))
    {
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setAccessibleName(title);
        setAccessibleDescription(detail);
        if (m_onEdit) {
            m_edit = new IconButton(QStringLiteral("rename"), core::L(QStringLiteral("profiles.edit")), this);
            connect(m_edit, &QToolButton::clicked, this, [this] { m_onEdit(); });
            m_edit->hide();
        }
        if (m_onDelete) {
            m_delete = new IconButton(QStringLiteral("close"), core::L(QStringLiteral("profiles.delete")), this);
            connect(m_delete, &QToolButton::clicked, this, [this] { m_onDelete(); });
            m_delete->hide();
        }
        setScale(1.0);
    }

    /// Grows the picture and the words with the page.
    void setScale(double scale)
    {
        m_scale = scale;
        setFixedSize(scaled(kTileWidth, scale), 2 * ringRoom() + scaled(kPictureSide, scale) + scaled(themeSpace(QStringLiteral("md")), scale)
                                                    + 2 * QFontMetrics(scaledFont(QStringLiteral("lg"), scale, true)).height()
                                                    + QFontMetrics(scaledFont(QStringLiteral("sm"), scale)).height());
        placeButtons();
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const int side = scaled(kPictureSide, m_scale);
        const QRectF circle((width() - side) / 2.0, ringRoom(), side, side);
        const bool lit = underMouse() || hasFocus();
        if (m_isAdd) {
            painter.setPen(QPen(themeColor(lit ? QStringLiteral("color.accent.text") : QStringLiteral("color.line.subtle")),
                                std::max(1.5, 2 * m_scale), Qt::DashLine));
            painter.setBrush(themeColor(lit ? QStringLiteral("color.bg.cardHover") : QStringLiteral("color.bg.card")));
            painter.drawEllipse(circle.adjusted(1, 1, -1, -1));
            const int icon = side / 3;
            painter.drawPixmap(QPointF(circle.center().x() - icon / 2.0, circle.center().y() - icon / 2.0),
                               themeIconPixmap(QStringLiteral("add"), icon, lit ? QStringLiteral("color.accent.text") : QStringLiteral("color.text.muted")));
        } else {
            paintAvatar(painter, circle, m_name, m_email, m_picture);
            if (lit) {
                const qreal ring = ringWidth();
                painter.setPen(QPen(themeColor(QStringLiteral("color.accent.text")), ring));
                painter.setBrush(Qt::NoBrush);
                painter.drawEllipse(circle.adjusted(-ring, -ring, ring, ring));
            }
            if (!m_kindIcon.isEmpty()) {
                // The kind, as a small round badge on the picture's lower right, cut out of the page.
                const qreal badge = side * 0.3;
                const QRectF spot(circle.right() - badge * 0.95, circle.bottom() - badge * 0.95, badge, badge);
                painter.setPen(QPen(themeColor(QStringLiteral("color.bg.base")), std::max(2.0, 3 * m_scale)));
                painter.setBrush(themeColor(QStringLiteral("color.bg.raised")));
                painter.drawEllipse(spot);
                const int icon = qRound(badge * 0.6);
                painter.drawPixmap(QPointF(spot.center().x() - icon / 2.0, spot.center().y() - icon / 2.0),
                                   themeIconPixmap(m_kindIcon, icon, QStringLiteral("color.text.primary")));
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
            painter.drawText(QRect(0, top + titleMetrics.height(), width(), detailMetrics.height()), Qt::AlignHCenter | Qt::AlignTop,
                             detailMetrics.elidedText(m_detail, Qt::ElideRight, width()));
        }
    }

    bool event(QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::HoverEnter:
        case QEvent::HoverLeave:
        case QEvent::FocusIn:
        case QEvent::FocusOut:
            showButtons();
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
        if (event->key() == Qt::Key_Delete && m_onDelete) {
            m_onDelete();
            return;
        }
        QAbstractButton::keyPressEvent(event);
    }

    /// Open, Edit…, Delete… — the same as the tile itself and its two buttons.
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        if (m_isAdd)
            return;
        QMenu menu(this);
        QAction *open = menu.addAction(themeIcon(QStringLiteral("switch-profile")), core::L(QStringLiteral("profiles.use")));
        QAction *edit = menu.addAction(themeIcon(QStringLiteral("rename")), core::L(QStringLiteral("profiles.edit")));
        menu.addSeparator();
        QAction *remove = menu.addAction(themeIcon(QStringLiteral("close")), core::L(QStringLiteral("profiles.delete")));
        remove->setEnabled(bool(m_onDelete));
        if (!m_onDelete)
            remove->setToolTip(core::L(QStringLiteral("profiles.cantDeleteActive")));
        menu.setToolTipsVisible(true);
        const QAction *picked = menu.exec(event->globalPos());
        if (picked == open)
            click();
        else if (picked == edit && m_onEdit)
            m_onEdit();
        else if (picked == remove && m_onDelete)
            m_onDelete();
    }

private:
    /// How thick the hover ring around the picture is.
    qreal ringWidth() const { return std::max<qreal>(Theme::instance().size(QStringLiteral("focusRing"), 2), 3 * m_scale); }
    /// The room kept above and below the picture so the ring around it is never cut off.
    int ringRoom() const { return int(std::ceil(2 * ringWidth())) + 1; }

    /// The pencil and ✕ sit at the picture's top right.
    void placeButtons()
    {
        const int side = scaled(kPictureSide, m_scale);
        int right = (width() + side) / 2;
        for (IconButton *button : {m_delete, m_edit}) {
            if (!button)
                continue;
            const QSize size = button->sizeHint();
            button->move(std::min(width() - size.width(), right - size.width() / 2), ringRoom());
            right -= size.width();
        }
    }

    void showButtons()
    {
        const bool shown = underMouse() || hasFocus() || (m_edit && m_edit->hasFocus()) || (m_delete && m_delete->hasFocus());
        for (IconButton *button : {m_edit, m_delete}) {
            if (button)
                button->setVisible(shown);
        }
        update();
    }

    QString m_title;
    QString m_detail;
    QString m_name;
    QString m_email;
    QPixmap m_picture;
    QString m_kindIcon;
    bool m_isAdd;
    std::function<void()> m_onEdit;
    std::function<void()> m_onDelete;
    IconButton *m_edit = nullptr;
    IconButton *m_delete = nullptr;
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
    layout->addStretch(3);

    connect(&core::Localization::instance(), &core::Localization::changed, this, &ProfilePickerPage::applyWording);
    connect(&Profile::instance(), &Profile::profilesChanged, this, &ProfilePickerPage::buildTiles);
    applyWording();
}

void ProfilePickerPage::applyWording()
{
    m_title->setText(core::L(QStringLiteral("profiles.pickerTitle")));
    m_subtitle->setText(core::L(QStringLiteral("profiles.pickerSubtitle")));
    m_back->setText(core::L(QStringLiteral("profiles.back")));
    buildTiles();
}

void ProfilePickerPage::refresh(bool canGoBack)
{
    m_back->setVisible(canGoBack);
    buildTiles();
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
            const QList<std::pair<QString, QString>> servers = profile.gitLabServersOf(id);
            login = servers.isEmpty() ? QString() : profile.gitLabLoginOf(id, QUrl(servers.first().first).host().toLower());
        }
        const QString detail = !record.label.isEmpty() && !record.name.isEmpty() ? record.name
                               : !login.isEmpty()                                ? QStringLiteral("@") + login
                                                                                 : record.email;
        std::function<void()> onDelete;
        if (id != active)
            onDelete = [this, id] { emit deleteRequested(id); };
        const QString kindIcon = kind == core::ProfileKind::GitHub   ? QStringLiteral("github")
                                 : kind == core::ProfileKind::GitLab ? QStringLiteral("gitlab")
                                                                     : QStringLiteral("account");
        const QString kindName = core::L(kind == core::ProfileKind::GitHub   ? QStringLiteral("profiles.kindGitHub")
                                         : kind == core::ProfileKind::GitLab ? QStringLiteral("profiles.kindGitLab")
                                                                             : QStringLiteral("profiles.kindWorkspace"));
        auto *tile = new ProfileTile(title, detail, record.name, record.email, profile.pictureOf(id), false,
                                     [this, id] { emit editRequested(id); }, onDelete, m_tiles, kindIcon);
        tile->setToolTip(id == active ? kindName + QStringLiteral(" · ") + core::L(QStringLiteral("profiles.inUse")) : kindName);
        connect(tile, &QAbstractButton::clicked, this, [this, id] { emit chosen(id); });
        m_tileList.append(tile);
    }
    auto *add = new ProfileTile(core::L(QStringLiteral("profiles.add")), QString(), QString(), QString(), QPixmap(), true, {}, {}, m_tiles);
    add->setToolTip(core::L(QStringLiteral("profiles.addHint")));
    connect(add, &QAbstractButton::clicked, this, &ProfilePickerPage::addRequested);
    m_tileList.append(add);
    for (QWidget *tile : std::as_const(m_tileList))
        static_cast<ProfileTile *>(tile)->setScale(m_scale);
    m_columns = 0;
    m_rows->invalidate();
    placeTiles();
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
