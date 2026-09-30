#include "core/model/BringBack.h"

#include <QFileInfo>

namespace gitease::core {
namespace {

bool touches(const FileChange &file, const QSet<QString> &paths)
{
    return paths.contains(file.path) || (!file.originalPath.isEmpty() && paths.contains(file.originalPath));
}

} // namespace

QStringList clashingFiles(const QList<FileChange> &entryFiles, const QSet<QString> &unsavedPaths)
{
    QStringList clashes;
    for (const FileChange &file : entryFiles) {
        if (touches(file, unsavedPaths))
            clashes.append(file.path);
    }
    return clashes;
}

BringBackPlan planBringBack(const QList<FileChange> &entryFiles, const QSet<QString> &unsavedPaths,
                            const BringBackRequest &request)
{
    const QSet<QString> requested(request.paths.cbegin(), request.paths.cend());
    BringBackPlan plan;
    for (const FileChange &file : entryFiles) {
        if (!requested.isEmpty() && !requested.contains(file.path)) {
            plan.stay.append(file.path);
            continue;
        }
        if (!touches(file, unsavedPaths)) {
            plan.apply.append(file.path);
            continue;
        }
        const auto choice = request.choices.constFind(file.path);
        if (choice == request.choices.cend()) {
            plan.undecided.append(file.path);
            plan.stay.append(file.path);
            continue;
        }
        switch (*choice) {
        case ClashChoice::KeepMine:
            plan.stay.append(file.path);
            break;
        case ClashChoice::UseKept:
            plan.apply.append(file.path);
            plan.overwrite.append(file.path);
            break;
        case ClashChoice::KeepBoth:
            if (file.kind == ChangeKind::Deleted)
                plan.stay.append(file.path);
            else
                plan.asCopy.append(file.path);
            break;
        }
    }
    return plan;
}

QString sideCopyPath(const QString &path, const QString &label, const std::function<bool(const QString &)> &taken)
{
    const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
    const QString folder = path.left(slash + 1);
    const QString name = path.mid(slash + 1);
    qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot > 0) {
        const qsizetype previous = name.lastIndexOf(QLatin1Char('.'), dot - 1);
        if (previous > 0 && name.mid(previous + 1, dot - previous - 1).compare(QLatin1StringView("tar"), Qt::CaseInsensitive) == 0)
            dot = previous;
    }
    const QString stem = dot > 0 ? name.left(dot) : name;
    const QString suffix = dot > 0 ? name.mid(dot) : QString();
    for (int n = 1;; ++n) {
        const QString tag = n == 1 ? label : QStringLiteral("%1 %2").arg(label).arg(n);
        const QString candidate = folder + stem + QStringLiteral(" (") + tag + QLatin1Char(')') + suffix;
        if (!taken(candidate))
            return candidate;
    }
}

} // namespace gitease::core
