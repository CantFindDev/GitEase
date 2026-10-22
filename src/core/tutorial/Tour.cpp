#include "core/tutorial/Tour.h"

#include "core/resources/ResourcePaths.h"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace gitease::core {
namespace {

/// The condition named `name` in tour.json; nullopt for a name that doesn't exist.
std::optional<TourCondition> conditionNamed(const QString &name)
{
    static const QHash<QString, TourCondition> names{
        {QStringLiteral("manual"), TourCondition::Manual},
        {QStringLiteral("filesChanged"), TourCondition::FilesChanged},
        {QStringLiteral("filesCleared"), TourCondition::FilesCleared},
        {QStringLiteral("saved"), TourCondition::Saved},
        {QStringLiteral("screenHistory"), TourCondition::ScreenHistory},
        {QStringLiteral("visiting"), TourCondition::Visiting},
        {QStringLiteral("returned"), TourCondition::Returned},
        {QStringLiteral("versionChanged"), TourCondition::VersionChanged},
        {QStringLiteral("onMain"), TourCondition::OnMain},
        {QStringLiteral("putAsideGrew"), TourCondition::PutAsideGrew},
        {QStringLiteral("putAsideShrank"), TourCondition::PutAsideShrank},
        {QStringLiteral("deciding"), TourCondition::Deciding},
        {QStringLiteral("decidedOrSynced"), TourCondition::DecidedOrSynced},
        {QStringLiteral("decided"), TourCondition::Decided},
        {QStringLiteral("sharedChanged"), TourCondition::SharedChanged},
        {QStringLiteral("advanced"), TourCondition::Advanced},
    };
    const auto found = names.constFind(name);
    if (found == names.constEnd())
        return std::nullopt;
    return *found;
}

/// The action named `name` in tour.json; nullopt for a name that doesn't exist.
std::optional<TourAction> actionNamed(const QString &name)
{
    if (name.isEmpty())
        return TourAction::None;
    if (name == QLatin1String("teammateStory"))
        return TourAction::TeammateStory;
    if (name == QLatin1String("teammateTitle"))
        return TourAction::TeammateTitle;
    return std::nullopt;
}

} // namespace

TourFacts TourFacts::from(const RepoStatus &status, const QList<PutAsideEntry> &kept)
{
    TourFacts facts;
    facts.headCommit = status.headCommit;
    facts.versionName = status.versionName;
    facts.visiting = status.isVisiting();
    facts.deciding = status.merging || status.replaying;
    facts.changedFiles = int(status.shownFiles().size());
    facts.putAside = int(std::count_if(kept.cbegin(), kept.cend(), [](const PutAsideEntry &entry) {
        return entry.kind == PutAsideEntry::Kind::PutAside;
    }));
    facts.aheadCount = status.aheadCount;
    facts.sharedCommit = status.sharedCommit;
    return facts;
}

std::optional<Tour> Tour::fromJson(const QByteArray &json)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return std::nullopt;
    Tour tour;
    for (const QJsonValue &chapterValue : document.object().value(QStringLiteral("chapters")).toArray()) {
        const QJsonObject chapter = chapterValue.toObject();
        const QString chapterId = chapter.value(QStringLiteral("id")).toString();
        if (chapterId.isEmpty())
            return std::nullopt;
        for (const QJsonValue &stepValue : chapter.value(QStringLiteral("steps")).toArray()) {
            const QJsonObject object = stepValue.toObject();
            TourStep step;
            step.id = object.value(QStringLiteral("id")).toString();
            step.chapter = chapterId;
            step.anchor = object.value(QStringLiteral("anchor")).toString();
            step.changeFile = object.value(QStringLiteral("changeFile")).toString();
            step.screen = object.value(QStringLiteral("screen")).toString();
            const std::optional<TourCondition> done = conditionNamed(object.value(QStringLiteral("done")).toString(QStringLiteral("manual")));
            const std::optional<TourAction> action = actionNamed(object.value(QStringLiteral("action")).toString());
            if (step.id.isEmpty() || !done || !action)
                return std::nullopt;
            step.done = *done;
            step.action = *action;
            if (object.contains(QStringLiteral("onlyIf"))) {
                step.onlyIf = conditionNamed(object.value(QStringLiteral("onlyIf")).toString());
                if (!step.onlyIf)
                    return std::nullopt;
            }
            tour.m_steps.append(step);
        }
    }
    return tour;
}

Tour Tour::shipped()
{
    QFile file(ResourcePaths::file(QStringLiteral("tutorial/tour.json")));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return fromJson(file.readAll()).value_or(Tour());
}

QStringList Tour::chapters() const
{
    QStringList chapters;
    for (const TourStep &step : m_steps) {
        if (!chapters.contains(step.chapter))
            chapters.append(step.chapter);
    }
    return chapters;
}

int Tour::chapterStart(const QString &chapter) const
{
    for (int index = 0; index < m_steps.size(); ++index) {
        if (m_steps[index].chapter == chapter)
            return index;
    }
    return -1;
}

int Tour::nextChapter(int index) const
{
    if (index < 0 || index >= m_steps.size())
        return int(m_steps.size());
    const QString chapter = m_steps[index].chapter;
    int next = index;
    while (next < m_steps.size() && m_steps[next].chapter == chapter)
        ++next;
    return next;
}

int Tour::nextShown(int index, const TourFacts &now) const
{
    for (int next = index + 1; next < m_steps.size(); ++next) {
        const std::optional<TourCondition> &onlyIf = m_steps[next].onlyIf;
        if (!onlyIf || holds(*onlyIf, now, now, now.changedFiles))
            return next;
    }
    return int(m_steps.size());
}

int Tour::previousShown(int index, const TourFacts &now) const
{
    for (int previous = index - 1; previous >= 0; --previous) {
        const std::optional<TourCondition> &onlyIf = m_steps[previous].onlyIf;
        if (!onlyIf || holds(*onlyIf, now, now, now.changedFiles))
            return previous;
    }
    return index;
}

std::pair<int, int> Tour::placeInChapter(int index) const
{
    if (index < 0 || index >= m_steps.size())
        return {0, 0};
    const QString chapter = m_steps[index].chapter;
    const int first = chapterStart(chapter);
    return {index - first + 1, nextChapter(index) - first};
}

bool Tour::holds(TourCondition condition, const TourFacts &start, const TourFacts &now, int peakChanged)
{
    switch (condition) {
    case TourCondition::Manual:
        return false;
    case TourCondition::FilesChanged:
        return now.changedFiles > 0;
    case TourCondition::FilesCleared:
        return now.changedFiles == 0 && std::max(peakChanged, start.changedFiles) > 0;
    case TourCondition::Saved:
        return now.headCommit != start.headCommit && !now.headCommit.isEmpty() && !now.visiting && !now.deciding;
    case TourCondition::ScreenHistory:
        return now.screen == QLatin1String("history");
    case TourCondition::Visiting:
        return now.visiting;
    case TourCondition::Returned:
        return !now.visiting && !now.versionName.isEmpty();
    case TourCondition::VersionChanged:
        return !now.versionName.isEmpty() && now.versionName != start.versionName && !now.visiting;
    case TourCondition::OnMain:
        return now.versionName == QLatin1String("main") && !now.visiting;
    case TourCondition::PutAsideGrew:
        return now.putAside > start.putAside;
    case TourCondition::PutAsideShrank:
        return now.putAside < start.putAside;
    case TourCondition::Deciding:
        return now.deciding;
    case TourCondition::DecidedOrSynced:
        return now.deciding || (start.aheadCount > 0 && now.aheadCount == 0);
    case TourCondition::Decided:
        return !now.deciding && (start.deciding || now.headCommit != start.headCommit);
    case TourCondition::SharedChanged:
        return now.sharedCommit != start.sharedCommit;
    case TourCondition::Advanced:
        return now.advanced;
    }
    return false;
}

} // namespace gitease::core
