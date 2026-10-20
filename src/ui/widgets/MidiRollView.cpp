#include "ui/widgets/MidiRollView.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/media/PianoPlayer.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/theme/ThemeDraft.h"
#include "ui/widgets/AudioCompareView.h"

#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QScrollBar>
#include <QSet>
#include <QSlider>
#include <QToolTip>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace gitease::ui {
namespace {

/// The largest MIDI file read for the roll; real songs are far smaller.
constexpr qint64 kMaxMidiBytes = 8 * 1024 * 1024;
/// The volume a new viewer starts at, in percent.
constexpr int kStartVolume = 80;
/// How much one notch of the wheel zooms.
constexpr qreal kWheelZoom = 1.15;
/// How far one notch of a sideways wheel moves a zoomed view, in views.
constexpr qreal kWheelScroll = 0.1;
/// The shortest stretch a zoomed view shows, in milliseconds.
constexpr qreal kClosestMs = 500;
/// The scroll bar's steps from the start of the song to the end.
constexpr int kPanSteps = 100000;

/// The song in `path`, or nothing when it cannot be read as MIDI.
std::optional<core::MidiSong> readSong(const QString &path)
{
    QFile file(path);
    if (file.size() > kMaxMidiBytes || !file.open(QIODevice::ReadOnly))
        return std::nullopt;
    return core::readMidi(file.readAll());
}

} // namespace

/// The stacked piano rolls, drawn like a music program's: a piano down the left whose keys sound
/// when pressed, a ruler of bars along the top, a row for every key with the black keys' rows
/// darker, beat and bar lines, and each note a rounded bar with its name. A click on the notes or
/// the ruler seeks; dragging there moves the playhead with the mouse and starts from where it is let go. Keys keep a readable height; when they don't all fit, both sides scroll up and
/// down together, starting around the notes.
class MidiRollView::Roll final : public QWidget {
public:
    explicit Roll(MidiRollView *view)
        : QWidget(view)
        , m_view(view)
        , m_noteNames(core::L(QStringLiteral("audio.noteNames")).split(QLatin1Char(',')))
        , m_scroll(new QScrollBar(Qt::Vertical, this))
    {
        setMinimumHeight(Theme::instance().size(QStringLiteral("audio.waveHeight"), 72) * 2);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName(core::L(QStringLiteral("audio.rollName")));
        m_scroll->hide();
        m_scroll->setCursor(Qt::ArrowCursor);
        connect(m_scroll, &QScrollBar::valueChanged, this, qOverload<>(&QWidget::update));
    }

    /// The songs changed: fit the scroll to the new keys and bring the notes into view.
    void songsChanged()
    {
        m_centre = true;
        updateScroll();
        update();
    }

    void setPlayhead(qint64 ms)
    {
        m_playheadMs = ms;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        const Theme &theme = Theme::instance();
        const QFont small = themeFont(QStringLiteral("sm"));
        const auto [lowest, highest] = keyRange();
        const int playing = m_view->playingSide();
        for (const Lane &lane : lanes()) {
            const Side &side = m_view->m_sides[lane.side];
            painter.setFont(small);
            painter.setPen(theme.color(QStringLiteral("color.text.muted")));
            QString title = side.label;
            if (side.song)
                title += QStringLiteral(" · ") + core::Ln(QStringLiteral("audio.noteCount"), int(side.song->notes.size()),
                                                          {{QStringLiteral("count"), side.song->notes.size()}});
            painter.drawText(lane.title, Qt::AlignLeft | Qt::AlignVCenter, title);
            painter.fillRect(lane.ruler.united(lane.grid), theme.color(QStringLiteral("color.bg.canvas")));
            if (!side.song) {
                painter.drawText(lane.grid, Qt::AlignCenter, core::L(QStringLiteral("audio.cantRead")));
                continue;
            }
            paintGrid(painter, lane, *side.song, lowest, highest);
            paintNotes(painter, lane, *side.song, lowest, highest, lane.side != playing);
            paintRuler(painter, lane, *side.song);
            if (const qreal x = xAt(lane, m_playheadMs / 1000.0); m_playheadMs > 0 && x >= lane.grid.left() && x <= lane.grid.right() + 1) {
                painter.setPen(QPen(theme.color(QStringLiteral("color.text.primary")), 1.5));
                painter.drawLine(QPointF(x, lane.ruler.top()), QPointF(x, lane.grid.bottom() + 1));
            }
            paintKeys(painter, lane, lowest, highest, soundingKeys(lane.side));
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        for (const Lane &lane : lanes()) {
            if (lane.keys.contains(event->position().toPoint())) {
                pressKey(keyAt(lane, event->position()));
                m_keyLane = lane.side;
                return;
            }
            if (lane.grid.united(lane.ruler).contains(event->position().toPoint())) {
                m_scrubLane = lane.side;
                m_view->startScrub();
                m_view->scrubTo(fractionAt(lane, event->position().x()));
                return;
            }
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!(event->buttons() & Qt::LeftButton))
            return;
        if (m_scrubLane >= 0) {
            for (const Lane &lane : lanes()) {
                if (lane.side == m_scrubLane)
                    m_view->scrubTo(fractionAt(lane, event->position().x()));
            }
            return;
        }
        if (m_pressedKey < 0)
            return;
        for (const Lane &lane : lanes()) {
            if (lane.side != m_keyLane)
                continue;
            const int key = keyAt(lane, event->position());
            if (key != m_pressedKey) {
                releaseKey();
                pressKey(key);
            }
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        if (m_keyLane >= 0) {
            releaseKey();
            m_keyLane = -1;
            return;
        }
        if (m_scrubLane < 0)
            return;
        for (const Lane &lane : lanes()) {
            if (lane.side == m_scrubLane)
                m_view->scrubTo(fractionAt(lane, event->position().x()));
        }
        m_scrubLane = -1;
        m_view->endScrub();
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        updateScroll();
    }

    void showEvent(QShowEvent *event) override
    {
        QWidget::showEvent(event);
        updateScroll();
    }

    /// Sideways (or with Shift) moves along a zoomed roll; with Ctrl, or when every key fits, the
    /// wheel zooms along time around the mouse; otherwise it scrolls the keys.
    void wheelEvent(QWheelEvent *event) override
    {
        const QPoint delta = event->angleDelta();
        if (std::abs(delta.x()) > std::abs(delta.y()) || (event->modifiers() & Qt::ShiftModifier))
            m_view->scrollBy(-(delta.x() != 0 ? delta.x() : delta.y()) / 120.0 * kWheelScroll);
        else if ((event->modifiers() & Qt::ControlModifier) || !m_scroll->isVisible())
            m_view->zoomBy(std::pow(kWheelZoom, delta.y() / 120.0), acrossAt(event->position().x()));
        else
            QCoreApplication::sendEvent(m_scroll, event);
        event->accept();
    }

    void hideEvent(QHideEvent *event) override
    {
        releaseKey();
        m_keyLane = -1;
        if (m_scrubLane >= 0) {
            m_scrubLane = -1;
            m_view->endScrub();
        }
        QWidget::hideEvent(event);
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::NativeGesture) {
            const auto *gesture = static_cast<QNativeGestureEvent *>(event);
            if (gesture->gestureType() == Qt::ZoomNativeGesture) {
                m_view->zoomBy(1 + gesture->value(), acrossAt(gesture->position().x()));
                return true;
            }
            if (gesture->gestureType() == Qt::SmartZoomNativeGesture) {
                m_view->setZoom(0);
                return true;
            }
        }
        if (event->type() == QEvent::ToolTip) {
            const auto *help = static_cast<QHelpEvent *>(event);
            for (const Lane &lane : lanes()) {
                if (lane.keys.contains(help->pos())) {
                    QToolTip::showText(help->globalPos(), core::L(QStringLiteral("audio.keysHint"),
                                                                  {{QStringLiteral("note"), noteName(keyAt(lane, help->pos()))}}),
                                       this);
                    return true;
                }
            }
            QToolTip::hideText();
            event->ignore();
            return true;
        }
        return QWidget::event(event);
    }

private:
    /// Where one side is drawn: its title, ruler, piano and notes.
    struct Lane {
        int side;
        QRect title;
        QRect ruler;
        QRect keys;
        QRect grid;
    };

    /// `front` laid over `back` at `opacity`: the colour a faded note shows.
    static QColor mixed(const QColor &front, const QColor &back, qreal opacity)
    {
        return QColor::fromRgbF(float(front.redF() * opacity + back.redF() * (1 - opacity)),
                                float(front.greenF() * opacity + back.greenF() * (1 - opacity)),
                                float(front.blueF() * opacity + back.blueF() * (1 - opacity)));
    }

    /// Whether `key` is a black key of the piano.
    static bool isBlack(int key)
    {
        const int step = key % 12;
        return step == 1 || step == 3 || step == 6 || step == 8 || step == 10;
    }

    /// `key`'s name as musicians write it, middle C (60) being C4.
    QString noteName(int key) const
    {
        const QString name = m_noteNames.value(key % 12);
        return core::L(QStringLiteral("audio.noteName"), {{QStringLiteral("name"), name}, {QStringLiteral("octave"), key / 12 - 1}});
    }

    /// The lowest and highest key shown: every note of both sides with a key to spare on each end,
    /// at least an octave, and white keys at both ends so the piano does not start halfway down a key.
    std::pair<int, int> keyRange() const
    {
        int lowest = 127;
        int highest = 0;
        for (const Side &side : m_view->m_sides) {
            if (!side.present || !side.song)
                continue;
            for (const core::MidiNote &note : side.song->notes) {
                lowest = std::min(lowest, note.pitch);
                highest = std::max(highest, note.pitch);
            }
        }
        if (lowest > highest) {
            lowest = 60;
            highest = 71;
        }
        lowest = std::max(0, lowest - 1);
        highest = std::min(127, highest + 1);
        while (highest - lowest < 11) {
            lowest = std::max(0, lowest - 1);
            highest = std::min(127, highest + 1);
        }
        if (isBlack(lowest))
            --lowest;
        if (isBlack(highest))
            ++highest;
        return {lowest, highest};
    }

    /// One lane for each side there is, stacked top to bottom with a small gap.
    QList<Lane> lanes() const
    {
        QList<int> shown;
        for (int i = 0; i < 2; ++i) {
            if (m_view->m_sides[i].present)
                shown.append(i);
        }
        QList<Lane> result;
        if (shown.isEmpty())
            return result;
        const Theme &theme = Theme::instance();
        const int gap = themeSpace(QStringLiteral("xs"));
        const int titleHeight = QFontMetrics(themeFont(QStringLiteral("sm"))).height() + gap;
        const int rulerHeight = QFontMetrics(themeFont(QStringLiteral("sm"))).height() + gap;
        const int keysWidth = std::min(width() / 3, theme.size(QStringLiteral("piano.keyboardWidth"), 56));
        const int right = width() - (m_scroll->isVisibleTo(this) ? m_scroll->sizeHint().width() : 0);
        const int laneHeight = height() / int(shown.size());
        for (int row = 0; row < shown.size(); ++row) {
            const int top = row * laneHeight;
            const int bottom = top + laneHeight - gap;
            Lane lane;
            lane.side = shown.at(row);
            lane.title = QRect(0, top, right, titleHeight);
            lane.ruler = QRect(keysWidth, top + titleHeight, right - keysWidth, rulerHeight);
            const int body = lane.ruler.bottom() + 1;
            lane.keys = QRect(0, body, keysWidth, std::max(0, bottom - body));
            lane.grid = QRect(keysWidth, body, right - keysWidth, lane.keys.height());
            result.append(lane);
        }
        return result;
    }

    /// The height of one key's row in `lane`: the keys share the height, but never get smaller
    /// than the theme's row so names stay readable.
    static qreal rowHeight(const Lane &lane, int lowest, int highest)
    {
        return std::max<qreal>(Theme::instance().size(QStringLiteral("piano.rowHeight"), 16),
                               qreal(lane.grid.height()) / (highest - lowest + 1));
    }

    /// The top of `key`'s row in `lane`, scrolled.
    qreal rowTop(const Lane &lane, int key, int lowest, int highest) const
    {
        return lane.grid.top() - m_scroll->value() + (highest - key) * rowHeight(lane, lowest, highest);
    }

    /// Shows the scroll bar when the keys are taller than a lane, and the first time it is laid out
    /// on screen after the songs changed, scrolls so the middle note sits in the middle.
    void updateScroll()
    {
        const auto [lowest, highest] = keyRange();
        QList<Lane> all = lanes();
        if (all.isEmpty()) {
            m_scroll->hide();
            return;
        }
        const Lane &first = all.constFirst();
        const qreal row = rowHeight(first, lowest, highest);
        const int extra = int(std::ceil(row * (highest - lowest + 1) - first.grid.height()));
        const bool needed = extra > 0;
        if (needed != m_scroll->isVisibleTo(this)) {
            m_scroll->setVisible(needed);
            all = lanes();
        }
        m_scroll->setRange(0, std::max(0, extra));
        m_scroll->setPageStep(std::max(1, first.grid.height()));
        m_scroll->setSingleStep(std::max(1, int(row)));
        const int top = all.constFirst().ruler.top();
        m_scroll->setGeometry(width() - m_scroll->sizeHint().width(), top, m_scroll->sizeHint().width(),
                              all.constLast().grid.bottom() + 1 - top);
        if (!m_centre || !needed || !isVisible())
            return;
        m_centre = false;
        QList<int> pitches;
        for (const Side &side : m_view->m_sides) {
            if (side.present && side.song) {
                for (const core::MidiNote &note : side.song->notes)
                    pitches.append(note.pitch);
            }
        }
        if (pitches.isEmpty())
            return;
        std::nth_element(pitches.begin(), pitches.begin() + pitches.size() / 2, pitches.end());
        const int middle = pitches.at(pitches.size() / 2);
        m_scroll->setValue(int((highest - middle + 0.5) * row - first.grid.height() / 2.0));
    }

    /// How far across the notes the point `x` is, 0 to 1; every lane's notes line up.
    double acrossAt(qreal x) const
    {
        const QList<Lane> all = lanes();
        if (all.isEmpty() || all.constFirst().grid.width() <= 0)
            return 0.5;
        const QRect grid = all.constFirst().grid;
        return std::clamp((x - grid.left()) / grid.width(), 0.0, 1.0);
    }

    /// How far through the roll the point `x` across `lane`'s notes is, 0 to 1, zoomed or not.
    double fractionAt(const Lane &lane, qreal x) const
    {
        if (lane.grid.width() <= 0)
            return 0.0;
        const double across = std::clamp((x - lane.grid.left()) / lane.grid.width(), 0.0, 1.0);
        return std::clamp(m_view->m_timeZoom.fractionAt(across), 0.0, 1.0);
    }

    /// Where `seconds` falls across `lane`'s notes, on the longer song's time scale and the zoom;
    /// left or right of the notes when it is out of view.
    qreal xAt(const Lane &lane, double seconds) const
    {
        const double span = std::max<qint64>(m_view->spanMs(), 1) / 1000.0;
        return lane.grid.left() + m_view->m_timeZoom.acrossAt(std::min(1.0, seconds / span)) * lane.grid.width();
    }

    /// The piano key at `point` in `lane`: a black key where it is drawn, otherwise the white key
    /// whose wider part reaches there.
    int keyAt(const Lane &lane, QPointF point) const
    {
        const auto [lowest, highest] = keyRange();
        const qreal row = rowHeight(lane, lowest, highest);
        const qreal fromTop = point.y() - lane.grid.top() + m_scroll->value();
        const int key = std::clamp(highest - int(std::floor(fromTop / row)), lowest, highest);
        if (!isBlack(key) || point.x() < lane.keys.left() + blackKeyWidth(lane))
            return key;
        const bool upper = fromTop - (highest - key) * row < row / 2;
        return std::clamp(upper ? key + 1 : key - 1, lowest, highest);
    }

    /// How far the black keys reach into the piano.
    static int blackKeyWidth(const Lane &lane)
    {
        return std::min(lane.keys.width() * 2 / 3, Theme::instance().size(QStringLiteral("piano.blackKeyWidth"), 34));
    }

    /// The keys that sound at the playhead while `side` plays, so the piano follows the song.
    QSet<int> soundingKeys(int side) const
    {
        QSet<int> keys;
        if (m_pressedKey >= 0 && side == m_keyLane)
            keys.insert(m_pressedKey);
        const Side &shown = m_view->m_sides[side];
        if (side != m_view->playingSide() || !shown.song || !m_view->m_player->isPlaying())
            return keys;
        const double now = m_playheadMs / 1000.0;
        for (const core::MidiNote &note : shown.song->notes) {
            if (note.start > now)
                break;
            if (note.end > now && !note.drum)
                keys.insert(note.pitch);
        }
        return keys;
    }

    /// The rows, darker for black keys and with a line under every C, then the beat and bar lines.
    void paintGrid(QPainter &painter, const Lane &lane, const core::MidiSong &song, int lowest, int highest) const
    {
        const Theme &theme = Theme::instance();
        const qreal row = rowHeight(lane, lowest, highest);
        painter.save();
        painter.setClipRect(lane.grid);
        const QColor blackRow = theme.color(QStringLiteral("color.piano.blackRow"));
        const QPen rowLine(theme.color(QStringLiteral("color.piano.beatLine")), 1);
        const QPen octaveLine(theme.color(QStringLiteral("color.piano.barLine")), 1);
        const bool rowLines = row >= themeSpace(QStringLiteral("xs"));
        for (int key = lowest; key <= highest; ++key) {
            const qreal top = rowTop(lane, key, lowest, highest);
            if (isBlack(key))
                painter.fillRect(QRectF(lane.grid.left(), top, lane.grid.width(), row), blackRow);
            if (key % 12 == 0 || rowLines) {
                painter.setPen(key % 12 == 0 ? octaveLine : rowLine);
                painter.drawLine(QPointF(lane.grid.left(), top + row), QPointF(lane.grid.right() + 1, top + row));
            }
        }
        const qreal beatGap = song.beats.size() > 1 ? xAt(lane, song.beats.at(1).time) - xAt(lane, song.beats.at(0).time) : 0;
        const int barStep = barLabelStep(lane, song);
        for (const core::MidiBeat &beat : song.beats) {
            if (beat.barStart && (beat.bar - 1) % barStep == 0)
                painter.setPen(octaveLine);
            else if (beatGap >= themeSpace(QStringLiteral("sm")) && barStep == 1)
                painter.setPen(rowLine);
            else
                continue;
            const qreal x = std::round(xAt(lane, beat.time)) + 0.5;
            painter.drawLine(QPointF(x, lane.grid.top()), QPointF(x, lane.grid.bottom() + 1));
        }
        painter.restore();
    }

    /// Every how many bars a bar gets its number and line, so the numbers never run together.
    int barLabelStep(const Lane &lane, const core::MidiSong &song) const
    {
        qreal barGap = 0;
        for (const core::MidiBeat &beat : song.beats) {
            if (beat.barStart && beat.bar == 2) {
                barGap = xAt(lane, beat.time) - xAt(lane, 0);
                break;
            }
        }
        if (barGap <= 0)
            return 1;
        const QFontMetricsF metrics(themeFont(QStringLiteral("sm")));
        const qreal needed = metrics.horizontalAdvance(QString::number(song.beats.constLast().bar)) + themeSpace(QStringLiteral("md"));
        int step = 1;
        while (barGap * step < needed && step < (1 << 20))
            step *= 2;
        return step;
    }

    /// The bar numbers along the top, each by a short tick at its bar line.
    void paintRuler(QPainter &painter, const Lane &lane, const core::MidiSong &song) const
    {
        const Theme &theme = Theme::instance();
        painter.save();
        painter.setClipRect(lane.ruler);
        painter.setFont(themeFont(QStringLiteral("sm")));
        const int step = barLabelStep(lane, song);
        const int pad = themeSpace(QStringLiteral("xs"));
        for (const core::MidiBeat &beat : song.beats) {
            if (!beat.barStart || (beat.bar - 1) % step != 0)
                continue;
            const qreal x = std::round(xAt(lane, beat.time)) + 0.5;
            painter.setPen(theme.color(QStringLiteral("color.piano.barLine")));
            painter.drawLine(QPointF(x, lane.ruler.top()), QPointF(x, lane.ruler.bottom() + 1));
            painter.setPen(theme.color(QStringLiteral("color.text.muted")));
            painter.drawText(QRectF(x + pad, lane.ruler.top(), lane.ruler.width(), lane.ruler.height()),
                             Qt::AlignLeft | Qt::AlignVCenter, QString::number(beat.bar));
        }
        painter.setPen(theme.color(QStringLiteral("color.line.subtle")));
        painter.drawLine(QPointF(lane.ruler.left(), lane.ruler.bottom() + 0.5), QPointF(lane.ruler.right() + 1, lane.ruler.bottom() + 0.5));
        painter.restore();
    }

    /// Each note as a rounded bar in its track's colour with a darker edge, named when it has room,
    /// on both sides so before and now can be compared note by note.
    void paintNotes(QPainter &painter, const Lane &lane, const core::MidiSong &song, int lowest, int highest, bool faded) const
    {
        const Theme &theme = Theme::instance();
        const qreal row = rowHeight(lane, lowest, highest);
        const qreal fade = theme.alpha(QStringLiteral("alpha.notGotYet"), 0.55);
        const QColor darkInk = theme.color(QStringLiteral("color.piano.noteInkDark"));
        const QColor lightInk = theme.color(QStringLiteral("color.piano.noteInkLight"));
        const QColor canvas = theme.color(QStringLiteral("color.bg.canvas"));
        const QColor blackRow = theme.color(QStringLiteral("color.piano.blackRow"));
        QFont nameFont = themeFont(QStringLiteral("sm"));
        const qreal nameHeight = QFontMetricsF(nameFont).height();
        const bool named = row + 1 >= nameHeight * 0.8;
        if (named && row < nameHeight)
            nameFont.setPixelSize(std::max(1, int(row)));
        const QFontMetricsF nameMetrics(nameFont);
        const int pad = themeSpace(QStringLiteral("xs"));
        painter.save();
        painter.setClipRect(lane.grid);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setFont(nameFont);
        for (const core::MidiNote &note : song.notes) {
            const qreal x = xAt(lane, note.start);
            const qreal w = std::max(1.5, xAt(lane, note.end) - x);
            const QRectF bar(x, rowTop(lane, note.pitch, lowest, highest), w, std::max(1.0, row));
            const QColor fill = theme.versionColor(note.track % 7);
            QColor body = fill;
            QColor edge = fill.darker(150);
            if (faded) {
                body.setAlphaF(float(fade));
                edge.setAlphaF(float(fade));
            }
            const qreal radius = std::min<qreal>(themeRadius(QStringLiteral("sm")), std::min(bar.width(), bar.height()) / 3);
            painter.setPen(bar.height() >= 3 && bar.width() >= 3 ? QPen(edge, 1) : Qt::NoPen);
            painter.setBrush(body);
            painter.drawRoundedRect(bar.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
            if (!named)
                continue;
            const QString name = noteName(note.pitch);
            if (nameMetrics.horizontalAdvance(name) + 2 * pad > bar.width())
                continue;
            const QColor seen = faded ? mixed(fill, isBlack(note.pitch) ? blackRow : canvas, fade) : fill;
            painter.setPen(ThemeDraft::contrast(darkInk, seen) >= ThemeDraft::contrast(lightInk, seen) ? darkInk : lightInk);
            painter.drawText(bar.adjusted(pad, 0, -pad, 0), Qt::AlignLeft | Qt::AlignVCenter, name);
        }
        painter.restore();
    }

    /// The piano down the left: white keys as wide as two rows where a black key sits between,
    /// black keys over them, keys that sound lit, and every C named.
    void paintKeys(QPainter &painter, const Lane &lane, int lowest, int highest, const QSet<int> &lit) const
    {
        const Theme &theme = Theme::instance();
        const qreal row = rowHeight(lane, lowest, highest);
        const QRectF keys(lane.keys);
        const qreal bottom = keys.top() + keys.height();
        const QColor pressed = theme.color(QStringLiteral("color.accent.base"));
        painter.save();
        painter.setClipRect(lane.keys);
        painter.fillRect(keys, theme.color(QStringLiteral("color.piano.whiteKey")));
        QFont label = themeFont(QStringLiteral("sm"));
        const qreal cHeight = row * 1.5;
        if (QFontMetricsF(label).height() > cHeight)
            label.setPixelSize(std::max(1, int(cHeight)));
        const bool named = QFontMetricsF(label).height() >= themeSpace(QStringLiteral("sm"));
        painter.setFont(label);
        const int pad = themeSpace(QStringLiteral("xs"));
        for (int key = lowest; key <= highest; ++key) {
            if (isBlack(key))
                continue;
            const qreal top = rowTop(lane, key, lowest, highest) - (key < highest && isBlack(key + 1) ? row / 2 : 0);
            const qreal under = rowTop(lane, key, lowest, highest) + row + (key > lowest && isBlack(key - 1) ? row / 2 : 0);
            const QRectF shape(keys.left(), top, keys.width(), under - top);
            if (lit.contains(key))
                painter.fillRect(shape, pressed);
            painter.setPen(theme.color(QStringLiteral("color.piano.keyLine")));
            painter.drawLine(QPointF(keys.left(), under - 0.5), QPointF(keys.right() + 1, under - 0.5));
            if (named && key % 12 == 0) {
                painter.setPen(lit.contains(key) ? theme.color(QStringLiteral("color.text.onAccent"))
                                                 : theme.color(QStringLiteral("color.piano.keyInk")));
                painter.drawText(shape.adjusted(0, 0, -pad, 0), Qt::AlignRight | Qt::AlignVCenter, noteName(key));
            }
        }
        const int blackWidth = blackKeyWidth(lane);
        for (int key = lowest; key <= highest; ++key) {
            if (!isBlack(key))
                continue;
            const QRectF shape(keys.left(), rowTop(lane, key, lowest, highest), blackWidth, row);
            painter.fillRect(shape, lit.contains(key) ? pressed : theme.color(QStringLiteral("color.piano.blackKey")));
        }
        painter.setPen(theme.color(QStringLiteral("color.piano.keyLine")));
        painter.drawLine(QPointF(keys.right() + 0.5, keys.top()), QPointF(keys.right() + 0.5, bottom));
        painter.restore();
    }

    /// Sounds `key` and lights it, unless the piano cannot sound.
    void pressKey(int key)
    {
        if (!m_view->pressKey(key))
            return;
        m_pressedKey = key;
        update();
    }

    /// Lets the key held with the mouse go.
    void releaseKey()
    {
        if (m_pressedKey < 0)
            return;
        m_view->m_player->releaseKey(m_pressedKey);
        m_pressedKey = -1;
        update();
    }

    MidiRollView *m_view;
    const QStringList m_noteNames;
    qint64 m_playheadMs = 0;
    int m_pressedKey = -1; ///< the key held down with the mouse
    int m_keyLane = -1;    ///< the side whose piano the mouse went down on
    int m_scrubLane = -1;  ///< the side whose notes the playhead is being dragged across
    QScrollBar *m_scroll;
    bool m_centre = true;  ///< bring the notes into view at the next layout
};

MidiRollView::MidiRollView(QWidget *parent)
    : QWidget(parent)
    , m_roll(new Roll(this))
    , m_pan(new QScrollBar(Qt::Horizontal, this))
    , m_transport(new QHBoxLayout)
    , m_player(new PianoPlayer(this))
    , m_play(new IconButton(QStringLiteral("play"), core::L(QStringLiteral("audio.playPiano")), this, false))
    , m_stop(new IconButton(QStringLiteral("stop"), core::L(QStringLiteral("audio.stop")), this, false))
    , m_seek(new QSlider(Qt::Horizontal, this))
    , m_time(new QLabel(this))
    , m_which(new SegmentedToggle(this))
    , m_volume(new QSlider(Qt::Horizontal, this))
{
    m_player->setVolume(kStartVolume / 100.0f);
    m_pan->setAccessibleName(core::L(QStringLiteral("audio.panName")));
    m_pan->hide();
    connect(m_pan, &QScrollBar::valueChanged, this, [this](int value) {
        m_timeZoom.scrollTo(double(value) / kPanSteps);
        m_roll->update();
    });
    m_volume->setRange(0, 100);
    m_volume->setValue(kStartVolume);
    m_volume->setMaximumWidth(Theme::instance().size(QStringLiteral("audio.volumeWidth"), 96));
    m_volume->setAccessibleName(core::L(QStringLiteral("audio.volume")));
    m_volume->setToolTip(core::L(QStringLiteral("audio.volume")));
    connect(m_volume, &QSlider::valueChanged, this, [this](int value) { m_player->setVolume(value / 100.0f); });
    m_seek->setRange(0, 1000);
    m_seek->setAccessibleName(core::L(QStringLiteral("audio.seek")));
    connect(m_seek, &QSlider::sliderPressed, this, &MidiRollView::startScrub);
    connect(m_seek, &QSlider::sliderMoved, this, [this](int value) { scrubTo(value / 1000.0); });
    connect(m_seek, &QSlider::sliderReleased, this, [this] {
        scrubTo(m_seek->value() / 1000.0);
        endScrub();
    });
    m_time->setFont(themeFont(QStringLiteral("sm")));
    m_time->setForegroundRole(QPalette::PlaceholderText);
    m_which->addOption(QStringLiteral("history"), core::L(QStringLiteral("audio.before")));
    m_which->addOption(QStringLiteral("changed-files"), core::L(QStringLiteral("audio.now")));
    m_which->setToolTip(core::L(QStringLiteral("audio.whichHint")));
    m_which->setAccessibleName(core::L(QStringLiteral("audio.whichHint")));
    connect(m_which, &SegmentedToggle::currentIndexChanged, this, &MidiRollView::choosePlayingSide);
    connect(m_play, &QToolButton::clicked, this, &MidiRollView::togglePlaying);
    connect(m_stop, &QToolButton::clicked, m_player, &PianoPlayer::stop);
    connect(m_player, &PianoPlayer::positionChanged, this, [this](qint64 position) {
        if (m_scrubMs >= 0)
            return;
        showPlayhead(position);
        updateTransport();
    });
    connect(m_player, &PianoPlayer::playingChanged, this, &MidiRollView::updateTransport);

    QHBoxLayout *transport = m_transport;
    transport->setSpacing(themeSpace(QStringLiteral("sm")));
    transport->addWidget(m_play);
    transport->addWidget(m_stop);
    transport->addWidget(m_time);
    transport->addStretch(1);
    transport->addWidget(m_which);
    auto *speaker = new QLabel(this);
    speaker->setPixmap(themeIcon(QStringLiteral("volume"), QStringLiteral("color.text.muted"))
                           .pixmap(Theme::instance().size(QStringLiteral("icon.sm"), 16)));
    transport->addWidget(speaker);
    transport->addWidget(m_volume);

    auto *layout = new QVBoxLayout(this);
    const int margin = themeSpace(QStringLiteral("md"));
    layout->setContentsMargins(margin, margin, margin, margin);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addWidget(m_roll, 1);
    layout->addWidget(m_pan);
    layout->addWidget(m_seek);
    layout->addLayout(transport);
}

MidiRollView::~MidiRollView()
{
    stop();
}

void MidiRollView::showMidi(const QString &beforeFile, const QString &afterFile, const QString &beforeLabel,
                            const QString &afterLabel)
{
    m_sides[0] = {beforeLabel.isEmpty() ? core::L(QStringLiteral("audio.before")) : beforeLabel, !beforeFile.isEmpty(),
                  beforeFile.isEmpty() ? std::nullopt : readSong(beforeFile)};
    m_sides[1] = {afterLabel.isEmpty() ? core::L(QStringLiteral("audio.now")) : afterLabel, !afterFile.isEmpty(),
                  afterFile.isEmpty() ? std::nullopt : readSong(afterFile)};
    m_which->setVisible(m_sides[0].present && m_sides[1].present);
    {
        const QSignalBlocker blocker(m_which);
        m_which->setCurrentIndex(1);
    }
    m_player->stop();
    m_timeZoom = {};
    choosePlayingSide();
    m_roll->songsChanged();
    m_roll->setPlayhead(0);
    viewMoved();
    updateTransport();
}

void MidiRollView::stop()
{
    m_player->stop();
}

void MidiRollView::hideEvent(QHideEvent *event)
{
    m_player->pause();
    QWidget::hideEvent(event);
}

int MidiRollView::playingSide() const
{
    if (!m_sides[0].present)
        return 1;
    if (!m_sides[1].present)
        return 0;
    return m_which->currentIndex() == 0 ? 0 : 1;
}

void MidiRollView::choosePlayingSide()
{
    const qint64 position = m_player->position();
    const bool playing = m_player->isPlaying();
    const Side &side = m_sides[playingSide()];
    m_player->setSong(side.song.value_or(core::MidiSong()));
    m_player->setPosition(position);
    if (playing)
        m_player->play();
    m_roll->update();
    updateTransport();
}

void MidiRollView::togglePlaying()
{
    if (!m_player->isPlaying() && !m_player->available()) {
        m_pianoMissing = true;
        updateTransport();
        return;
    }
    if (m_player->isPlaying())
        m_player->pause();
    else
        m_player->play();
    updateTransport();
}

bool MidiRollView::pressKey(int key)
{
    if (!m_player->available()) {
        m_pianoMissing = true;
        updateTransport();
        return false;
    }
    m_player->pressKey(key);
    return true;
}

void MidiRollView::startScrub()
{
    m_playAfterScrub = m_player->isPlaying();
    if (m_playAfterScrub)
        m_player->pause();
    m_scrubMs = m_player->position();
}

void MidiRollView::scrubTo(double fraction)
{
    if (m_scrubMs < 0)
        return;
    m_scrubMs = qint64(fraction * spanMs());
    showPlayhead(m_scrubMs);
    updateTransport();
}

void MidiRollView::endScrub()
{
    if (m_scrubMs < 0)
        return;
    const qint64 span = spanMs();
    const double fraction = span > 0 ? double(m_scrubMs) / span : 0;
    m_scrubMs = -1;
    seekToFraction(fraction);
    if (m_playAfterScrub)
        m_player->play();
    m_playAfterScrub = false;
    updateTransport();
}

void MidiRollView::seekToFraction(double fraction)
{
    m_player->setPosition(qint64(fraction * spanMs()));
}

void MidiRollView::updateTransport()
{
    const bool playing = m_player->isPlaying() || (m_scrubMs >= 0 && m_playAfterScrub);
    const bool canPlay = m_player->duration() > 0 && !m_pianoMissing;
    m_play->setEnabled(canPlay);
    m_stop->setEnabled(canPlay);
    m_seek->setEnabled(canPlay);
    m_play->setIconName(playing ? QStringLiteral("pause") : QStringLiteral("play"));
    m_play->setToolTip(core::L(m_pianoMissing ? QStringLiteral("audio.pianoMissing")
                               : playing     ? QStringLiteral("audio.pause")
                                             : QStringLiteral("audio.playPiano")));
    const qint64 span = spanMs();
    const qint64 position = m_scrubMs >= 0 ? m_scrubMs : m_player->position();
    if (!m_seek->isSliderDown())
        m_seek->setValue(span > 0 ? int(position * 1000 / span) : 0);
    m_time->setText(AudioCompareView::clock(position) + QStringLiteral(" / ") + AudioCompareView::clock(m_player->duration()));
}

qreal MidiRollView::currentZoom() const
{
    return m_sides[0].song || m_sides[1].song ? m_timeZoom.zoom() : 0;
}

void MidiRollView::setZoom(qreal zoom)
{
    const qint64 span = spanMs();
    const qint64 position = m_scrubMs >= 0 ? m_scrubMs : m_player->position();
    const qreal playhead = span > 0 ? m_timeZoom.acrossAt(double(position) / span) : -1;
    m_timeZoom.zoomTo(zoom <= 0 ? 1 : zoom, playhead >= 0 && playhead <= 1 ? playhead : 0.5, maxZoom());
    viewMoved();
}

void MidiRollView::setZoomControls(QWidget *controls)
{
    if (m_transport->indexOf(controls) < 0)
        m_transport->insertWidget(m_transport->indexOf(m_which), controls);
}

void MidiRollView::zoomBy(qreal factor, qreal across)
{
    m_timeZoom.zoomTo(m_timeZoom.zoom() * factor, across, maxZoom());
    viewMoved();
}

void MidiRollView::scrollBy(qreal views)
{
    m_timeZoom.scrollBy(views);
    viewMoved();
}

qreal MidiRollView::maxZoom() const
{
    return std::max<qreal>(1, spanMs() / kClosestMs);
}

void MidiRollView::viewMoved()
{
    {
        const QSignalBlocker quiet(m_pan);
        const int page = std::max(1, int(std::round(m_timeZoom.span() * kPanSteps)));
        m_pan->setRange(0, std::max(0, kPanSteps - page));
        m_pan->setPageStep(page);
        m_pan->setSingleStep(std::max(1, page / 10));
        m_pan->setValue(int(std::round(m_timeZoom.start() * kPanSteps)));
    }
    m_pan->setVisible(!m_timeZoom.fitting());
    m_roll->update();
    emit zoomChanged();
}

void MidiRollView::showPlayhead(qint64 ms)
{
    m_roll->setPlayhead(ms);
    const qint64 span = spanMs();
    if (m_timeZoom.fitting() || span <= 0)
        return;
    const qreal start = m_timeZoom.start();
    m_timeZoom.follow(double(ms) / span);
    if (m_timeZoom.start() != start)
        viewMoved();
}

qint64 MidiRollView::spanMs() const
{
    double length = 0;
    for (const Side &side : m_sides) {
        if (side.song)
            length = std::max(length, side.song->length);
    }
    return qint64(length * 1000);
}

} // namespace gitease::ui
