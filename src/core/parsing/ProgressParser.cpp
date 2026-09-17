#include "core/parsing/ProgressParser.h"

#include <QRegularExpression>

namespace gitease::core {

std::optional<ProgressUpdate> parseProgressLine(const QString &line)
{
    // "remote: " prefix appears for server-side phases such as "Counting objects".
    static const QRegularExpression pattern(
        QStringLiteral(R"(^(?:remote:\s*)?([A-Za-z][A-Za-z ]*?):\s+(\d{1,3})%)"));
    const QRegularExpressionMatch match = pattern.match(line.trimmed());
    if (!match.hasMatch())
        return std::nullopt;
    const int percent = match.captured(2).toInt();
    if (percent > 100)
        return std::nullopt;
    return ProgressUpdate{match.captured(1), percent};
}

} // namespace gitease::core
