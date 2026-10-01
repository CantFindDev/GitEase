#include "core/notes/NoteRefs.h"

namespace gitease::core {

QList<NoteRun> parseNoteText(const QString &text)
{
    QList<NoteRun> runs;
    QString words;
    const auto flushWords = [&runs, &words] {
        if (!words.isEmpty())
            runs.append({false, words});
        words.clear();
    };
    const qsizetype size = text.size();
    qsizetype i = 0;
    while (i < size) {
        if (text.at(i) == QLatin1Char('\\') && QStringView(text).mid(i + 1, 2) == QLatin1String("#{")) {
            words += QLatin1String("#{");
            i += 3;
            continue;
        }
        if (QStringView(text).mid(i, 2) == QLatin1String("#{")) {
            QString path;
            qsizetype j = i + 2;
            while (j < size && text.at(j) != QLatin1Char('}')) {
                if (text.at(j) == QLatin1Char('\\') && j + 1 < size
                    && (text.at(j + 1) == QLatin1Char('}') || text.at(j + 1) == QLatin1Char('\\'))) {
                    path += text.at(j + 1);
                    j += 2;
                    continue;
                }
                path += text.at(j);
                ++j;
            }
            if (j < size && !path.isEmpty()) {
                flushWords();
                runs.append({true, path});
                i = j + 1;
                continue;
            }
        }
        words += text.at(i);
        ++i;
    }
    flushWords();
    return runs;
}

QString fileRef(const QString &path)
{
    QString escaped = path;
    escaped.replace(QLatin1Char('\\'), QLatin1String("\\\\"));
    escaped.replace(QLatin1Char('}'), QLatin1String("\\}"));
    return QLatin1String("#{") + escaped + QLatin1Char('}');
}

QString escapeNoteWords(const QString &words)
{
    QString escaped = words;
    escaped.replace(QLatin1String("#{"), QLatin1String("\\#{"));
    return escaped;
}

QString readableNoteText(const QString &text)
{
    QString readable;
    for (const NoteRun &run : parseNoteText(text))
        readable += run.isFile ? QLatin1Char('#') + run.text.section(QLatin1Char('/'), -1) : run.text;
    return readable;
}

QStringList filesInNote(const QString &text)
{
    QStringList files;
    for (const NoteRun &run : parseNoteText(text)) {
        if (run.isFile && !files.contains(run.text))
            files.append(run.text);
    }
    return files;
}

} // namespace gitease::core
