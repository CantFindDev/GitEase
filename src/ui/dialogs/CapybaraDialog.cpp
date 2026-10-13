#include "ui/dialogs/CapybaraDialog.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/FlowLayout.h"
#include "ui/components/Labels.h"
#include "ui/components/Paint.h"
#include "ui/theme/Theme.h"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// The room between a choice's picture and its outline.
constexpr int kOutlineGap = 3;

/// The wording key part of a kind of part ("capybara.eyes.<id>").
QString partKey(CapybaraPart part)
{
    switch (part) {
    case CapybaraPart::Palette:
        return QStringLiteral("palette");
    case CapybaraPart::Eyes:
        return QStringLiteral("eyes");
    case CapybaraPart::Mouth:
        return QStringLiteral("mouth");
    case CapybaraPart::Item:
        break;
    }
    return QStringLiteral("item");
}

/// One choice in a row: a small capybara wearing it, a white outline round the chosen one.
class ChoiceButton final : public QAbstractButton {
public:
    explicit ChoiceButton(QWidget *parent)
        : QAbstractButton(parent)
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
    }

    /// Shows `picture`, the capybara as it would be with this choice.
    void setPicture(const QPixmap &picture)
    {
        m_picture = picture;
        update();
    }

    QSize sizeHint() const override
    {
        const int side = Theme::instance().size(QStringLiteral("mascot.sm"), 44) + 2 * kOutlineGap;
        return {side, side};
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        const QRectF inner = QRectF(rect()).adjusted(kOutlineGap, kOutlineGap, -kOutlineGap, -kOutlineGap);
        painter.drawPixmap(inner, m_picture, QRectF(m_picture.rect()));
        if (isChecked() || underMouse()) {
            const qreal radius = avatarRadius(inner.width()) + kOutlineGap - 1;
            painter.setPen(QPen(themeColor(isChecked() ? QStringLiteral("color.text.primary") : QStringLiteral("color.text.muted")), 1.5));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), radius, radius);
        }
        if (hasFocus() && focusPolicy() != Qt::NoFocus && !isChecked())
            paintFocusRing(painter, rect(), avatarRadius(inner.width()) + kOutlineGap);
    }

private:
    QPixmap m_picture;
};

} // namespace

CapybaraDialog::CapybaraDialog(const core::CapybaraLook &start, QWidget *parent)
    : QDialog(parent)
    , m_look(start)
    , m_preview(new QLabel(this))
{
    setWindowTitle(core::L(QStringLiteral("capybara.title")));
    const int side = Theme::instance().size(QStringLiteral("avatar.picture"), 96);
    m_preview->setFixedSize(side, side);

    auto *shuffle = new PillButton(core::L(QStringLiteral("capybara.shuffle")), PillButton::Variant::Secondary, this);
    shuffle->setIconName(QStringLiteral("refresh"));
    shuffle->setToolTip(core::L(QStringLiteral("capybara.shuffleHint")));
    connect(shuffle, &QPushButton::clicked, this, [this] {
        m_look = randomCapybara();
        refresh();
    });
    auto *top = new QHBoxLayout;
    top->setSpacing(themeSpace(QStringLiteral("lg")));
    top->addWidget(m_preview);
    top->addWidget(shuffle, 0, Qt::AlignVCenter);
    top->addStretch(1);

    auto *cancel = new PillButton(core::L(QStringLiteral("profiles.cancel")), PillButton::Variant::Secondary, this);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    auto *use = new PillButton(core::L(QStringLiteral("capybara.use")), PillButton::Variant::Primary, this);
    connect(use, &QPushButton::clicked, this, &QDialog::accept);
    auto *footer = new QHBoxLayout;
    footer->setSpacing(themeSpace(QStringLiteral("sm")));
    footer->addStretch(1);
    footer->addWidget(cancel);
    footer->addWidget(use);

    auto *layout = new QVBoxLayout(this);
    const int gutter = themeSpace(QStringLiteral("lg"));
    layout->setContentsMargins(gutter, gutter, gutter, gutter);
    layout->setSpacing(themeSpace(QStringLiteral("xs")));
    layout->addLayout(top);
    addRow(layout, CapybaraPart::Palette, QStringLiteral("capybara.partPalette"));
    addRow(layout, CapybaraPart::Eyes, QStringLiteral("capybara.partEyes"));
    addRow(layout, CapybaraPart::Mouth, QStringLiteral("capybara.partMouth"));
    addRow(layout, CapybaraPart::Item, QStringLiteral("capybara.partItem"));
    layout->addSpacing(themeSpace(QStringLiteral("md")));
    layout->addLayout(footer);
    setMinimumWidth(600);
    refresh();
}

void CapybaraDialog::addRow(QVBoxLayout *into, CapybaraPart part, const QString &labelKey)
{
    into->addWidget(new SectionLabel(core::L(labelKey), this));
    auto *row = new QWidget(this);
    row->setAccessibleName(core::L(labelKey));
    auto *flow = new FlowLayout(row, themeSpace(QStringLiteral("xs")));
    auto *group = new QButtonGroup(row);
    for (const QString &id : capybaraChoices(part)) {
        auto *button = new ChoiceButton(row);
        const QString name = core::L(QStringLiteral("capybara.%1.%2").arg(partKey(part), id));
        button->setToolTip(name);
        button->setAccessibleName(name);
        group->addButton(button);
        flow->addWidget(button);
        m_choices.append({part, id, button});
        connect(button, &QAbstractButton::clicked, this, [this, part, id] {
            m_look = withCapybaraPart(m_look, part, id);
            refresh();
        });
    }
    into->addWidget(row);
}

void CapybaraDialog::refresh()
{
    m_preview->setPixmap(shaped(m_look, m_preview->width()));
    const int side = Theme::instance().size(QStringLiteral("mascot.sm"), 44);
    for (const Choice &choice : std::as_const(m_choices)) {
        auto *button = static_cast<ChoiceButton *>(choice.button);
        button->setPicture(shaped(withCapybaraPart(m_look, choice.part, choice.id), side));
        button->setChecked(capybaraPartOf(m_look, choice.part) == choice.id);
    }
}

QPixmap CapybaraDialog::shaped(const core::CapybaraLook &look, int side) const
{
    const qreal ratio = devicePixelRatioF();
    const QImage drawn = capybaraImage(look, int(side * ratio));
    QPixmap picture(drawn.size());
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setClipPath(avatarShape(QRectF(drawn.rect())));
    painter.drawImage(0, 0, drawn);
    painter.end();
    picture.setDevicePixelRatio(ratio);
    return picture;
}

QPixmap CapybaraDialog::picture(int pixels) const
{
    return QPixmap::fromImage(capybaraImage(m_look, pixels));
}

} // namespace gitease::ui
