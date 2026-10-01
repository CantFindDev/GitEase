#include "ui/widgets/MidiRollView.h"

#include "core/i18n/Localization.h"
#include "ui/theme/Theme.h"

#include <QFile>
#include <QPainter>

#include <algorithm>

namespace gitease::ui {
namespace {

/// The largest MIDI file read for the roll; real songs are far smaller.
constexpr qint64 kMaxMidiBytes = 8 * 1024 * 1024;

/// The song in `path`, or nothing when it cannot be read as MIDI.
std::optional<core::MidiSong> readSong(const QString &path)
{
    QFile file(path);
    if (file.size() > kMaxMidiBytes || !file.open(QIODevice::ReadOnly))
        return std::nullopt;
    return core::readMidi(file.readAll());
}

} // namespace

MidiRollView::MidiRollView(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(Theme::instance().size(QStringLiteral("audio.waveHeight"), 72) * 2);
    setAccessibleName(core::L(QStringLiteral("audio.rollName")));
}

void MidiRollView::showMidi(const QString &beforeFile, const QString &afterFile, const QString &beforeLabel,
                            const QString &afterLabel)
{
    m_sides[0] = {beforeLabel.isEmpty() ? core::L(QStringLiteral("audio.before")) : beforeLabel, !beforeFile.isEmpty(),
                  beforeFile.isEmpty() ? std::nullopt : readSong(beforeFile)};
    m_sides[1] = {afterLabel.isEmpty() ? core::L(QStringLiteral("audio.now")) : afterLabel, !afterFile.isEmpty(),
                  afterFile.isEmpty() ? std::nullopt : readSong(afterFile)};
    update();
}

void MidiRollView::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Theme &theme = Theme::instance();
    const int margin = themeSpace(QStringLiteral("md"));
    const QRect area = rect().adjusted(margin, margin, -margin, -margin);
    const QFont small = themeFont(QStringLiteral("sm"));
    const int labelHeight = QFontMetrics(small).height() + themeSpace(QStringLiteral("xs"));

    double length = 0;
    int lowest = 127;
    int highest = 0;
    QList<int> shown;
    for (int i = 0; i < 2; ++i) {
        if (!m_sides[i].present)
            continue;
        shown.append(i);
        if (!m_sides[i].song)
            continue;
        length = std::max(length, m_sides[i].song->length);
        for (const core::MidiNote &note : m_sides[i].song->notes) {
            lowest = std::min(lowest, note.pitch);
            highest = std::max(highest, note.pitch);
        }
    }
    if (shown.isEmpty())
        return;
    if (lowest > highest) {
        lowest = 60;
        highest = 72;
    }
    const int rowHeight = area.height() / int(shown.size());
    for (int row = 0; row < shown.size(); ++row) {
        const Side &side = m_sides[shown.at(row)];
        const QRect box(area.left(), area.top() + row * rowHeight, area.width(), rowHeight - themeSpace(QStringLiteral("xs")));
        painter.setFont(small);
        painter.setPen(theme.color(QStringLiteral("color.text.muted")));
        QString title = side.label;
        if (side.song)
            title += QStringLiteral(" · ") + core::Ln(QStringLiteral("audio.noteCount"), int(side.song->notes.size()),
                                                      {{QStringLiteral("count"), side.song->notes.size()}});
        painter.drawText(QRect(box.left(), box.top(), box.width(), labelHeight), Qt::AlignLeft | Qt::AlignVCenter, title);
        const QRect roll = box.adjusted(0, labelHeight, 0, 0);
        painter.fillRect(roll, theme.color(QStringLiteral("color.bg.canvas")));
        if (!side.song) {
            painter.drawText(roll, Qt::AlignCenter, core::L(QStringLiteral("audio.cantRead")));
            continue;
        }
        const double span = std::max(length, 0.001);
        const qreal keyHeight = qreal(roll.height()) / (highest - lowest + 1);
        painter.setPen(Qt::NoPen);
        for (const core::MidiNote &note : side.song->notes) {
            const qreal x = roll.left() + note.start / span * roll.width();
            const qreal w = std::max(1.5, (note.end - note.start) / span * roll.width());
            const qreal y = roll.bottom() - (note.pitch - lowest + 1) * keyHeight;
            painter.setBrush(theme.versionColor(note.track % 7));
            painter.drawRect(QRectF(x, y, w, std::max(1.0, keyHeight - 1)));
        }
    }
}

} // namespace gitease::ui
