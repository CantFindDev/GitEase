#include "ui/widgets/ColorPicker.h"

#include "core/i18n/Localization.h"
#include "ui/components/Paint.h"
#include "ui/theme/Theme.h"

#include <QKeyEvent>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace gitease::ui {
namespace {

/// The mark on the field and on the strip, and how far an arrow key moves it (Shift: ten times).
constexpr qreal kMark = 12;
constexpr qreal kKeyStep = 0.01;
/// The field's and the strip's heights. Shapes of one control, like a dialog's minimum width.
constexpr int kFieldHeight = 168;
constexpr int kStripHeight = 16;

/// How far an arrow key press moves, as a share of the whole: more with Shift.
qreal keyStep(const QKeyEvent *event)
{
    return event->modifiers().testFlag(Qt::ShiftModifier) ? 10 * kKeyStep : kKeyStep;
}

/// Draws the round mark at `centre` showing `color`, ringed so it reads on any colour under it.
void paintMark(QPainter &painter, const QPointF &centre, const QColor &color)
{
    painter.setPen(QPen(themeColor(QStringLiteral("color.backdrop.black")), 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(centre, kMark / 2 + 1, kMark / 2 + 1);
    painter.setPen(QPen(themeColor(QStringLiteral("color.backdrop.white")), 2));
    painter.setBrush(color);
    painter.drawEllipse(centre, kMark / 2, kMark / 2);
}

} // namespace

/// Every shade of one hue: more colour to the right, darker downwards.
class ColorField final : public QWidget {
public:
    explicit ColorField(QWidget *parent)
        : QWidget(parent)
    {
        setFixedHeight(kFieldHeight);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::CrossCursor);
        setAccessibleName(core::L(QStringLiteral("themeEditor.shade")));
    }

    /// Shows the mark at `saturation`, `value` over the shades of `hue`.
    void set(qreal hue, qreal saturation, qreal value)
    {
        m_hue = hue;
        m_saturation = saturation;
        m_value = value;
        update();
    }

    std::function<void(qreal saturation, qreal value)> chosen;

protected:
    /// The field, its mark, and the focus ring.
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF area = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const qreal radius = themeRadius(QStringLiteral("sm"));
        QPainterPath shape;
        shape.addRoundedRect(area, radius, radius);
        painter.save();
        painter.setClipPath(shape);
        QLinearGradient across(area.topLeft(), area.topRight());
        across.setColorAt(0, QColor::fromHsvF(0, 0, 1));
        across.setColorAt(1, QColor::fromHsvF(float(m_hue), 1, 1));
        painter.fillRect(area, across);
        QLinearGradient down(area.topLeft(), area.bottomLeft());
        down.setColorAt(0, QColor::fromHsvF(0, 0, 0, 0));
        down.setColorAt(1, QColor::fromHsvF(0, 0, 0, 1));
        painter.fillRect(area, down);
        painter.restore();
        painter.setPen(QPen(themeColor(QStringLiteral("color.line.subtle")), 1));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(shape);
        paintMark(painter, QPointF(area.left() + m_saturation * area.width(), area.top() + (1 - m_value) * area.height()),
                  QColor::fromHsvF(float(m_hue), float(m_saturation), float(m_value)));
        if (hasFocus())
            paintFocusRing(painter, rect(), radius);
    }

    /// A press or a drag chooses the shade under the pointer.
    void mousePressEvent(QMouseEvent *event) override { pick(event->position()); }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (event->buttons().testFlag(Qt::LeftButton))
            pick(event->position());
    }

    /// Arrow keys move the mark.
    void keyPressEvent(QKeyEvent *event) override
    {
        const qreal step = keyStep(event);
        qreal saturation = m_saturation;
        qreal value = m_value;
        switch (event->key()) {
        case Qt::Key_Left: saturation -= step; break;
        case Qt::Key_Right: saturation += step; break;
        case Qt::Key_Up: value += step; break;
        case Qt::Key_Down: value -= step; break;
        default:
            QWidget::keyPressEvent(event);
            return;
        }
        if (chosen)
            chosen(std::clamp(saturation, 0.0, 1.0), std::clamp(value, 0.0, 1.0));
    }

private:
    /// Chooses the shade at `point`.
    void pick(const QPointF &point)
    {
        if (chosen && width() > 1 && height() > 1)
            chosen(std::clamp(point.x() / (width() - 1), 0.0, 1.0), std::clamp(1 - point.y() / (height() - 1), 0.0, 1.0));
    }

    qreal m_hue = 0;
    qreal m_saturation = 0;
    qreal m_value = 0;
};

/// The hues side by side, red round to red.
class HueStrip final : public QWidget {
public:
    explicit HueStrip(QWidget *parent)
        : QWidget(parent)
    {
        setFixedHeight(kStripHeight);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName(core::L(QStringLiteral("themeEditor.hue")));
    }

    /// Shows the mark at `hue` (0 to 1).
    void set(qreal hue)
    {
        m_hue = hue;
        update();
    }

    std::function<void(qreal hue)> chosen;

protected:
    /// The strip, its mark, and the focus ring.
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF area = track();
        const qreal radius = area.height() / 2;
        QLinearGradient hues(area.topLeft(), area.topRight());
        constexpr int kStops = 6;
        for (int stop = 0; stop <= kStops; ++stop)
            hues.setColorAt(qreal(stop) / kStops, QColor::fromHsvF(float(stop == kStops ? 0 : qreal(stop) / kStops), 1, 1));
        painter.setPen(QPen(themeColor(QStringLiteral("color.line.subtle")), 1));
        painter.setBrush(hues);
        painter.drawRoundedRect(area, radius, radius);
        paintMark(painter, QPointF(area.left() + m_hue * area.width(), area.center().y()), QColor::fromHsvF(float(m_hue), 1, 1));
        if (hasFocus())
            paintFocusRing(painter, rect(), height() / 2.0);
    }

    /// A press or a drag chooses the hue under the pointer.
    void mousePressEvent(QMouseEvent *event) override { pick(event->position()); }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (event->buttons().testFlag(Qt::LeftButton))
            pick(event->position());
    }

    /// Left and right move along the hues.
    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() != Qt::Key_Left && event->key() != Qt::Key_Right) {
            QWidget::keyPressEvent(event);
            return;
        }
        const qreal step = event->key() == Qt::Key_Left ? -keyStep(event) : keyStep(event);
        if (chosen)
            chosen(std::clamp(m_hue + step, 0.0, 1.0));
    }

private:
    /// The coloured part, inset so the mark at either end stays inside the widget.
    QRectF track() const { return QRectF(rect()).adjusted(kMark / 2 + 1, 2.5, -kMark / 2 - 1, -2.5); }

    /// Chooses the hue at `point`.
    void pick(const QPointF &point)
    {
        const QRectF area = track();
        if (chosen && area.width() > 0)
            chosen(std::clamp((point.x() - area.left()) / area.width(), 0.0, 1.0));
    }

    qreal m_hue = 0;
};

ColorPicker::ColorPicker(QWidget *parent)
    : QWidget(parent)
    , m_field(new ColorField(this))
    , m_hues(new HueStrip(this))
    , m_written(new QLineEdit(this))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
    layout->addWidget(m_field);
    layout->addWidget(m_hues);
    layout->addWidget(m_written);

    m_written->setFont(themeMonoFont(QStringLiteral("md")));
    m_written->setMaxLength(7);
    m_written->setAccessibleName(core::L(QStringLiteral("themeEditor.written")));
    m_written->setToolTip(core::L(QStringLiteral("themeEditor.writtenHint")));

    m_field->chosen = [this](qreal saturation, qreal value) { choose(m_hue, saturation, value, true); };
    // A hue of exactly 1 is red again, which QColor writes as 0: kept just short so the mark stays put.
    m_hues->chosen = [this](qreal hue) { choose(std::min(hue, 0.999), m_saturation, m_value, true); };
    connect(m_written, &QLineEdit::textEdited, this, [this](const QString &typed) {
        // Whole colours only: half a colour typed so far changes nothing.
        static const QRegularExpression whole(QStringLiteral("^#?[0-9a-fA-F]{6}$"));
        const QString trimmed = typed.trimmed();
        if (!whole.match(trimmed).hasMatch())
            return;
        const QColor color(trimmed.startsWith(QLatin1Char('#')) ? trimmed : QLatin1Char('#') + trimmed);
        const qreal hue = color.hsvHueF() < 0 ? m_hue : color.hsvHueF();
        choose(hue, color.hsvSaturationF(), color.valueF(), false);
    });
    connect(m_written, &QLineEdit::editingFinished, this, [this] { refresh(true); });
    refresh(true);
}

void ColorPicker::setColor(const QColor &color)
{
    if (!color.isValid() || color.rgb() == this->color().rgb())
        return;
    if (color.hsvHueF() >= 0)
        m_hue = color.hsvHueF();
    m_saturation = color.hsvSaturationF();
    m_value = color.valueF();
    refresh(true);
}

QColor ColorPicker::color() const
{
    return QColor::fromHsvF(float(m_hue), float(m_saturation), float(m_value));
}

void ColorPicker::refresh(bool writeToo)
{
    m_field->set(m_hue, m_saturation, m_value);
    m_hues->set(m_hue);
    if (writeToo)
        m_written->setText(color().name(QColor::HexRgb).toUpper());
}

void ColorPicker::choose(qreal hue, qreal saturation, qreal value, bool writeToo)
{
    m_hue = hue;
    m_saturation = saturation;
    m_value = value;
    refresh(writeToo);
    emit colorEdited(color());
}

} // namespace gitease::ui
