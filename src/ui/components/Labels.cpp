#include "ui/components/Labels.h"
#include "ui/components/Paint.h"

#include "ui/components/Buttons.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QHBoxLayout>
#include <QPainter>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// How many average characters wide an empty screen's card gets: short lines read better than one
/// sentence stretched across a wide pane.
constexpr int kEmptyStateChars = 56;

// Makes a label read in a muted colour through its palette, so it follows the theme.
void makeMuted(QLabel *label)
{
    label->setForegroundRole(QPalette::PlaceholderText);
}

} // namespace

PaneHeader::PaneHeader(const QString &iconName, const QString &title, QWidget *parent)
    : QWidget(parent)
    , m_icon(new QLabel(this))
    , m_title(new QLabel(title, this))
    , m_subtitle(new QLabel(this))
    , m_actions(new QHBoxLayout)
{
    QFont titleFont = themeFont(QStringLiteral("title"));
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    m_title->setAccessibleName(title);
    m_subtitle->setFont(themeFont(QStringLiteral("sm")));
    makeMuted(m_subtitle);
    m_subtitle->setWordWrap(true);
    m_subtitle->hide();
    setIconName(iconName);

    auto *titleRow = new QHBoxLayout;
    titleRow->setContentsMargins(0, 0, 0, 0);
    titleRow->setSpacing(themeSpace(QStringLiteral("sm")));
    titleRow->addWidget(m_icon, 0, Qt::AlignVCenter);
    titleRow->addWidget(m_title, 1, Qt::AlignVCenter);
    m_actions->setSpacing(themeSpace(QStringLiteral("sm")));
    titleRow->addLayout(m_actions);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("xs")));
    layout->addLayout(titleRow);
    layout->addWidget(m_subtitle);
    setMinimumHeight(Theme::instance().size(QStringLiteral("control"), 28));
}

void PaneHeader::setTitle(const QString &title)
{
    m_title->setText(title);
    m_title->setAccessibleName(title);
}

void PaneHeader::setSubtitle(const QString &subtitle)
{
    m_subtitle->setText(subtitle);
    m_subtitle->setVisible(!subtitle.isEmpty());
}

void PaneHeader::setIconName(const QString &iconName, const QString &colorToken)
{
    const int size = Theme::instance().size(QStringLiteral("icon.sm"), 16);
    m_icon->setVisible(!iconName.isEmpty());
    if (!iconName.isEmpty())
        m_icon->setPixmap(themeIconPixmap(iconName, size, colorToken));
}

void PaneHeader::addAction(QWidget *widget)
{
    m_actions->addWidget(widget);
}

Card::Card(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_StyledBackground, false);
}

void Card::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    CardStyle style;
    style.outlined = true;
    paintCard(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), style);
}

SectionLabel::SectionLabel(const QString &text, QWidget *parent)
    : QLabel(text, parent)
{
    QFont labelFont = themeFont(QStringLiteral("sm"));
    labelFont.setBold(true);
    labelFont.setLetterSpacing(QFont::AbsoluteSpacing, 0.6);
    setFont(labelFont);
    makeMuted(this);
    setContentsMargins(0, themeSpace(QStringLiteral("md")), 0, 0);
    setAccessibleName(text);
}

EmptyState::EmptyState(MascotFace face, const QString &title, const QString &body, QWidget *parent)
    : QWidget(parent)
    , m_box(new QWidget(this))
    , m_picture(new QLabel(m_box))
    , m_title(new QLabel(m_box))
    , m_body(new QLabel(m_box))
    , m_layout(new QVBoxLayout(m_box))
{
    setFace(face);
    m_picture->setAlignment(Qt::AlignCenter);
    QFont titleFont = themeFont(QStringLiteral("title"));
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    m_title->setAlignment(Qt::AlignCenter);
    m_title->setWordWrap(true);
    m_body->setAlignment(Qt::AlignCenter);
    m_body->setWordWrap(true);
    makeMuted(m_body);
    m_box->setMaximumWidth(fontMetrics().averageCharWidth() * kEmptyStateChars);
    setText(title, body);

    const int padding = themeSpace(QStringLiteral("xl"));
    m_layout->setContentsMargins(padding, padding, padding, padding);
    m_layout->setSpacing(themeSpace(QStringLiteral("sm")));
    m_layout->addWidget(m_picture, 0, Qt::AlignHCenter);
    m_layout->addWidget(m_title);
    m_layout->addWidget(m_body);

    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->addStretch(1);
    row->addWidget(m_box, 100);
    row->addStretch(1);
    auto *outer = new QVBoxLayout(this);
    outer->addStretch(1);
    outer->addLayout(row);
    outer->addStretch(1);
}

void EmptyState::setFace(MascotFace face)
{
    m_picture->setPixmap(themeMascot(face));
}

void EmptyState::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    CardStyle style;
    style.fillToken = QStringLiteral("color.bg.card");
    style.radiusToken = QStringLiteral("lg");
    paintCard(painter, m_box->geometry(), style);
}

void EmptyState::setText(const QString &title, const QString &body)
{
    m_title->setText(title);
    m_body->setText(body);
    m_body->setVisible(!body.isEmpty());
    setAccessibleName(title);
    setAccessibleDescription(body);
}

PillButton *EmptyState::setButton(const QString &text, const QString &iconName)
{
    if (!m_button) {
        m_button = new PillButton(text, PillButton::Variant::Primary, m_box);
        m_layout->addSpacing(themeSpace(QStringLiteral("sm")));
        m_layout->addWidget(m_button, 0, Qt::AlignHCenter);
    }
    m_button->setText(text);
    m_button->setIconName(iconName);
    return m_button;
}

Chip::Chip(const QString &text, ChipStyle style, QWidget *parent)
    : QWidget(parent)
    , m_text(text)
    , m_style(style)
{
    setFont(themeFont(QStringLiteral("sm")));
    setAccessibleName(text);
}

void Chip::setText(const QString &text)
{
    m_text = text;
    setAccessibleName(text);
    updateGeometry();
    update();
}

void Chip::setDotColor(const QColor &color)
{
    m_dot = color;
    update();
}

QSize Chip::sizeHint() const
{
    return chipSize(m_text, font(), m_style).toSize() + QSize(1, 1);
}

void Chip::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const QSizeF size = chipSize(m_text, font(), m_style);
    paintChip(painter, QRectF(QPointF(0, (height() - size.height()) / 2), size), m_text, font(), m_style, m_dot);
}

CountBadge::CountBadge(QWidget *parent)
    : QWidget(parent)
{
    QFont badgeFont = themeFont(QStringLiteral("sm"));
    badgeFont.setBold(true);
    setFont(badgeFont);
    hide();
}

void CountBadge::setCount(int count)
{
    m_count = count;
    setVisible(count > 0);
    setAccessibleName(QString::number(count));
    updateGeometry();
    update();
}

QSize CountBadge::sizeHint() const
{
    const int height = fontMetrics().height() + 2;
    return {std::max(height, fontMetrics().horizontalAdvance(QString::number(m_count)) + height / 2 + 4), height};
}

void CountBadge::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF pill = QRectF(QPointF(0, 0), sizeHint()).translated(0, (height() - sizeHint().height()) / 2.0);
    painter.setPen(Qt::NoPen);
    painter.setBrush(themeColor(QStringLiteral("color.bg.hover")));
    const qreal corner = themeRadius(QStringLiteral("sm"));
    painter.drawRoundedRect(pill, corner, corner);
    painter.setPen(themeColor(QStringLiteral("color.text.primary")));
    painter.drawText(pill, Qt::AlignCenter, QString::number(m_count));
}

Avatar::Avatar(const QString &name, const QString &email, const QString &sizeToken, QWidget *parent)
    : QWidget(parent)
    , m_sizeToken(sizeToken)
{
    setPerson(name, email);
}

void Avatar::setPerson(const QString &name, const QString &email)
{
    m_name = name;
    m_email = email;
    setAccessibleName(name);
    setToolTip(name);
    update();
}

QSize Avatar::sizeHint() const
{
    const int side = Theme::instance().size(QStringLiteral("avatar.") + m_sizeToken, 20);
    return {side, side};
}

void Avatar::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    paintAvatar(painter, rect(), m_name, m_email);
}

StatusGlyph::StatusGlyph(core::ChangeKind kind, const QString &word, QWidget *parent)
    : QWidget(parent)
    , m_kind(kind)
{
    setToolTip(word);
    setAccessibleName(word);
}

QSize StatusGlyph::sizeHint() const
{
    const int side = Theme::instance().size(QStringLiteral("glyph"), 12) + 4;
    return {side, side};
}

void StatusGlyph::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const int side = Theme::instance().size(QStringLiteral("glyph"), 12);
    paintStatusGlyph(painter, QRectF(rect().center().x() - side / 2.0, rect().center().y() - side / 2.0, side, side),
                     m_kind);
}

} // namespace gitease::ui
