#include "core/lfs/IgnoreList.h"

#include <QDir>
#include <QSet>

#include <algorithm>

namespace gitease::core {
namespace {

/// The file split into lines without their endings; a final newline adds no empty line.
QStringList linesOf(const QByteArray &text)
{
    QStringList lines = QString::fromUtf8(text).split(QLatin1Char('\n'));
    if (!lines.isEmpty() && lines.constLast().isEmpty())
        lines.removeLast();
    for (QString &line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
    }
    return lines;
}

/// Where GitEase's section starts and ends (header index, one past its last line), or -1.
std::pair<qsizetype, qsizetype> sectionOf(const QStringList &lines)
{
    const qsizetype header = lines.indexOf(IgnoreList::sectionHeader());
    if (header < 0)
        return {-1, -1};
    qsizetype end = header + 1;
    while (end < lines.size() && !lines.at(end).trimmed().isEmpty())
        ++end;
    return {header, end};
}

} // namespace

QString IgnoreList::escaped(const QString &part)
{
    QString out;
    out.reserve(part.size() + 4);
    for (const QChar c : part) {
        if (c == QLatin1Char('\\') || c == QLatin1Char('*') || c == QLatin1Char('?') || c == QLatin1Char('['))
            out += QLatin1Char('\\');
        out += c;
    }
    if (out.endsWith(QLatin1Char(' ')))
        out.insert(out.size() - 1, QLatin1Char('\\'));
    return out;
}

QList<IgnoreChoice> IgnoreList::choicesFor(const QString &path, bool isFolder)
{
    QList<IgnoreChoice> choices;
    QString clean = path;
    while (clean.endsWith(QLatin1Char('/')))
        clean.chop(1);
    if (clean.isEmpty())
        return choices;

    const QStringList parts = clean.split(QLatin1Char('/'));
    const QString name = parts.constLast();
    const qsizetype slash = clean.lastIndexOf(QLatin1Char('/'));
    const QString parent = slash > 0 ? clean.left(slash) : QString();

    if (isFolder) {
        choices.append({IgnoreScope::Folder, QLatin1Char('/') + escaped(clean) + QLatin1Char('/'), name});
    } else {
        choices.append({IgnoreScope::File, QLatin1Char('/') + escaped(clean), name});
        const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
        if (dot > 0 && dot < name.size() - 1) {
            const QString ending = name.mid(dot);
            choices.append({IgnoreScope::Type, QLatin1Char('*') + escaped(ending), ending});
        }
        if (!parent.isEmpty()) {
            choices.append({IgnoreScope::Folder, QLatin1Char('/') + escaped(parent) + QLatin1Char('/'),
                            parent.section(QLatin1Char('/'), -1)});
        }
    }

    const QString top = parts.constFirst();
    const QString topLine = QLatin1Char('/') + escaped(top) + QLatin1Char('/');
    const bool hasTop = parts.size() > (isFolder ? 1 : 2);
    if (hasTop)
        choices.append({IgnoreScope::TopFolder, topLine, top});
    return choices;
}

QStringList IgnoreList::addedByGitEase(const QByteArray &gitignore)
{
    const QStringList lines = linesOf(gitignore);
    const auto [header, end] = sectionOf(lines);
    if (header < 0)
        return {};
    return lines.mid(header + 1, end - header - 1);
}

QByteArray IgnoreList::updated(const QByteArray &gitignore, const QStringList &add, const QStringList &remove)
{
    QStringList lines = linesOf(gitignore);
    const bool crlf = gitignore.contains("\r\n");
    auto [header, end] = sectionOf(lines);

    QStringList section = header < 0 ? QStringList() : lines.mid(header + 1, end - header - 1);
    QSet<QString> elsewhere;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        if (header < 0 || i < header || i >= end)
            elsewhere.insert(lines.at(i));
    }

    for (const QString &line : add) {
        if (!line.isEmpty() && !elsewhere.contains(line))
            section.append(line);
    }
    section.removeIf([&remove](const QString &line) { return remove.contains(line); });
    // Sorted, but every exception ("!...") after the rules: the last line that matches wins, so an
    // exception sorted before the rule it answers would bring nothing back.
    std::sort(section.begin(), section.end(), [](const QString &a, const QString &b) {
        const bool aBack = a.startsWith(QLatin1Char('!'));
        const bool bBack = b.startsWith(QLatin1Char('!'));
        return aBack != bBack ? bBack : a < b;
    });
    section.erase(std::unique(section.begin(), section.end()), section.end());

    if (header >= 0) {
        lines.remove(header, end - header);
        if (header > 0 && header < lines.size() && lines.at(header).trimmed().isEmpty()
            && lines.at(header - 1).trimmed().isEmpty())
            lines.removeAt(header);
    } else {
        header = lines.size();
    }
    if (!section.isEmpty()) {
        QStringList block{sectionHeader()};
        block += section;
        const bool needsGapBefore = header > 0 && !lines.at(header - 1).trimmed().isEmpty();
        const bool needsGapAfter = header < lines.size() && !lines.at(header).trimmed().isEmpty();
        if (needsGapAfter)
            block.append(QString());
        if (needsGapBefore)
            block.prepend(QString());
        for (qsizetype i = 0; i < block.size(); ++i)
            lines.insert(header + i, block.at(i));
    }
    while (!lines.isEmpty() && lines.constLast().trimmed().isEmpty())
        lines.removeLast();

    if (lines.isEmpty())
        return {};
    const QString newline = crlf ? QStringLiteral("\r\n") : QStringLiteral("\n");
    return (lines.join(newline) + newline).toUtf8();
}

QString IgnoreList::exceptionFor(const QString &path, bool isFolder)
{
    QString clean = path;
    while (clean.endsWith(QLatin1Char('/')))
        clean.chop(1);
    QStringList parts = clean.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (QString &part : parts)
        part = escaped(part);
    return QStringLiteral("!/") + parts.join(QLatin1Char('/')) + (isFolder ? QStringLiteral("/") : QString());
}

QByteArray IgnoreList::withoutLine(const QByteArray &gitignore, int lineNumber, const QString &expected)
{
    QStringList lines = linesOf(gitignore);
    if (lineNumber < 1 || lineNumber > lines.size() || lines.at(lineNumber - 1).trimmed() != expected.trimmed())
        return gitignore;
    lines.removeAt(lineNumber - 1);
    while (!lines.isEmpty() && lines.constLast().trimmed().isEmpty())
        lines.removeLast();
    // A GitEase section left with only its heading goes too.
    const auto [header, end] = sectionOf(lines);
    if (header >= 0 && end == header + 1) {
        lines.removeAt(header);
        if (header > 0 && header < lines.size() && lines.at(header).trimmed().isEmpty() && lines.at(header - 1).trimmed().isEmpty())
            lines.removeAt(header);
        while (!lines.isEmpty() && lines.constLast().trimmed().isEmpty())
            lines.removeLast();
    }
    if (lines.isEmpty())
        return {};
    const QString newline = gitignore.contains("\r\n") ? QStringLiteral("\r\n") : QStringLiteral("\n");
    return (lines.join(newline) + newline).toUtf8();
}

QList<IgnoreRule> IgnoreList::rulesOf(const QByteArray &gitignore)
{
    const QStringList lines = linesOf(gitignore);
    const auto [header, end] = sectionOf(lines);
    QList<IgnoreRule> rules;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const QString pattern = lines.at(i).trimmed();
        if (pattern.isEmpty() || pattern.startsWith(QLatin1Char('#')))
            continue;
        IgnoreRule rule;
        rule.line = int(i + 1);
        rule.pattern = pattern;
        rule.byGitEase = header >= 0 && i > header && i < end;
        rule.exception = pattern.startsWith(QLatin1Char('!'));
        rules.append(rule);
    }
    return rules;
}

QList<LeftOutMatch> IgnoreList::parseCheckIgnore(const QByteArray &output)
{
    const QList<QByteArray> fields = output.split('\0');
    QList<LeftOutMatch> matches;
    for (qsizetype i = 0; i + 3 < fields.size(); i += 4) {
        bool numeric = false;
        LeftOutMatch match;
        match.listPath = QString::fromUtf8(fields.at(i));
        match.line = fields.at(i + 1).toInt(&numeric);
        match.pattern = QString::fromUtf8(fields.at(i + 2));
        match.path = QString::fromUtf8(fields.at(i + 3));
        // A path no rule matched comes back with empty fields (only with --non-matching).
        if (numeric && !match.listPath.isEmpty() && !match.path.isEmpty())
            matches.append(match);
    }
    return matches;
}

bool IgnoreList::isProjectList(const QString &listPath)
{
    const QString name = listPath.section(QLatin1Char('/'), -1);
    return name == QLatin1String(".gitignore") && !QDir::isAbsolutePath(listPath) && !listPath.startsWith(QLatin1String(".git/"))
        && !listPath.startsWith(QLatin1String("../"));
}

} // namespace gitease::core
