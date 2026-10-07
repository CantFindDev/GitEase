#include "ui/widgets/BinaryCard.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QLabel>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// The side of the kind icon or picture on the card, in pixels (docs/ui/06 §3).
constexpr int kPictureSide = 96;

} // namespace

BinaryCard::BinaryCard(QWidget *parent)
    : QWidget(parent)
    , m_picture(new QLabel(this))
    , m_kind(new QLabel(this))
    , m_sizes(new QLabel(this))
    , m_note(new QLabel(this))
    , m_open(new PillButton(core::L(QStringLiteral("inspector.open")), PillButton::Variant::Secondary, this))
{
    m_picture->setAlignment(Qt::AlignCenter);
    m_picture->setMinimumSize(kPictureSide, kPictureSide);
    QFont kindFont = themeFont(QStringLiteral("lg"));
    kindFont.setBold(true);
    m_kind->setFont(kindFont);
    for (QLabel *label : {m_kind, m_sizes, m_note}) {
        label->setAlignment(Qt::AlignCenter);
        label->setWordWrap(true);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    }
    m_sizes->setForegroundRole(QPalette::PlaceholderText);
    m_note->setForegroundRole(QPalette::PlaceholderText);
    m_open->setIconName(QStringLiteral("external-link"));
    m_open->setToolTip(core::L(QStringLiteral("inspector.openHint")));
    connect(m_open, &QPushButton::clicked, this, &BinaryCard::openRequested);

    auto *layout = new QVBoxLayout(this);
    const int room = themeSpace(QStringLiteral("xl"));
    layout->setContentsMargins(room, room, room, room);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addStretch();
    layout->addWidget(m_picture, 0, Qt::AlignHCenter);
    layout->addSpacing(themeSpace(QStringLiteral("sm")));
    layout->addWidget(m_kind);
    layout->addWidget(m_sizes);
    layout->addWidget(m_note);
    layout->addSpacing(themeSpace(QStringLiteral("sm")));
    layout->addWidget(m_open, 0, Qt::AlignHCenter);
    layout->addStretch();

    connect(&Theme::instance(), &Theme::changed, this, [this] {
        if (!m_iconName.isEmpty() && !m_hasPicture)
            m_picture->setPixmap(themeIconPixmap(m_iconName, kPictureSide, kindColorToken(m_iconName)));
    });
}

void BinaryCard::showFile(const QString &iconName, const QString &kind, const QString &sizes, const QString &note,
                          bool canOpen)
{
    m_iconName = iconName;
    m_hasPicture = false;
    m_picture->setPixmap(themeIconPixmap(iconName, kPictureSide, kindColorToken(iconName)));
    m_kind->setText(kind);
    m_sizes->setText(sizes);
    m_sizes->setVisible(!sizes.isEmpty());
    m_note->setText(note);
    m_note->setVisible(!note.isEmpty());
    m_open->setVisible(canOpen);
}

void BinaryCard::setKind(const QString &iconName, const QString &kind)
{
    m_iconName = iconName;
    m_kind->setText(kind);
    if (!m_hasPicture)
        m_picture->setPixmap(themeIconPixmap(iconName, kPictureSide, kindColorToken(iconName)));
}

void BinaryCard::setPicture(const QPixmap &picture)
{
    m_hasPicture = !picture.isNull();
    if (picture.isNull()) {
        m_picture->setPixmap(themeIconPixmap(m_iconName, kPictureSide, kindColorToken(m_iconName)));
        return;
    }
    const qreal dpr = devicePixelRatioF();
    QPixmap scaled = picture.scaled(QSize(kPictureSide, kPictureSide) * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    scaled.setDevicePixelRatio(dpr);
    m_picture->setPixmap(scaled);
}

} // namespace gitease::ui
