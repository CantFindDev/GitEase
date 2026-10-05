#include "core/console/AnsiText.h"

namespace gitease::core {

QList<AnsiSpan> parseAnsi(const QString &text)
{
    QList<AnsiSpan> spans;
    AnsiSpan current;
    const auto flush = [&spans, &current] {
        if (!current.text.isEmpty())
            spans.append(current);
        current.text.clear();
    };

    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (c != QChar(0x1b)) {
            current.text += c;
            continue;
        }
        if (i + 1 >= text.size() || text.at(i + 1) != QLatin1Char('[')) {
            ++i;
            continue;
        }
        qsizetype end = i + 2;
        while (end < text.size() && !text.at(end).isLetter())
            ++end;
        if (end >= text.size())
            break;
        if (text.at(end) == QLatin1Char('m')) {
            flush();
            const QStringList codes = text.mid(i + 2, end - i - 2).split(QLatin1Char(';'));
            for (const QString &code : codes) {
                const int value = code.isEmpty() ? 0 : code.toInt();
                if (value == 0) {
                    current.color = -1;
                    current.bold = false;
                } else if (value == 1) {
                    current.bold = true;
                } else if (value == 22) {
                    current.bold = false;
                } else if (value >= 30 && value <= 37) {
                    current.color = value - 30;
                } else if (value >= 90 && value <= 97) {
                    current.color = value - 90;
                } else if (value == 39) {
                    current.color = -1;
                }
            }
        }
        i = end;
    }
    flush();
    return spans;
}

} // namespace gitease::core
