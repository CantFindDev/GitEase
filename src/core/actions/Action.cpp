#include "core/actions/Action.h"

#include "core/local/SharedRecords.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace gitease::core::Actions {
namespace {

const QRegularExpression &placeholder()
{
    static const QRegularExpression pattern(QStringLiteral("\\{([^{}\\s]*)\\}"));
    return pattern;
}

QString kindText(ActionVariable::Kind kind)
{
    switch (kind) {
    case ActionVariable::Kind::Ask:
        return QStringLiteral("ask");
    case ActionVariable::Kind::Choice:
        return QStringLiteral("choice");
    case ActionVariable::Kind::List:
        return QStringLiteral("list");
    }
    return QStringLiteral("ask");
}

QString whenText(ActionStep::When when)
{
    switch (when) {
    case ActionStep::When::Always:
        return QStringLiteral("always");
    case ActionStep::When::IfPreviousWorked:
        return QStringLiteral("ifWorked");
    case ActionStep::When::IfPreviousFailed:
        return QStringLiteral("ifFailed");
    }
    return QStringLiteral("always");
}

QStringList stringList(const QJsonValue &value)
{
    QStringList items;
    for (const QJsonValue &item : value.toArray())
        items.append(item.toString());
    return items;
}

ActionProblem problemAt(int step, const QString &key, const QVariantMap &params = {})
{
    ActionProblem problem;
    problem.key = key;
    problem.params = params;
    problem.step = step;
    return problem;
}

/// The command's words with every {name} kept as written.
std::optional<QStringList> words(const QString &command)
{
    return CommandSafety::splitCommandLine(command);
}

} // namespace

const QStringList &builtInNames()
{
    static const QStringList names{QStringLiteral("version"), QStringLiteral("versions"), QStringLiteral("branch"),
                                   QStringLiteral("branches"), QStringLiteral("changedFiles"), QStringLiteral("today"),
                                   QStringLiteral("me"),       QStringLiteral("email"),        QStringLiteral("server"),
                                   QStringLiteral("snapshot")};
    return names;
}

bool isValidName(const QString &name)
{
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z][A-Za-z0-9_]*$"));
    return pattern.match(name).hasMatch();
}

QStringList namesUsed(const QString &command)
{
    QStringList names;
    auto matches = placeholder().globalMatch(command);
    while (matches.hasNext()) {
        const QString name = matches.next().captured(1);
        if (!names.contains(name))
            names.append(name);
    }
    return names;
}

QList<ActionProblem> check(const Action &action)
{
    QList<ActionProblem> problems;
    if (action.name.trimmed().isEmpty())
        problems.append(problemAt(-1, QStringLiteral("noName")));
    if (action.steps.isEmpty())
        problems.append(problemAt(-1, QStringLiteral("noSteps")));

    QSet<QString> known(builtInNames().cbegin(), builtInNames().cend());
    for (const ActionVariable &variable : action.variables) {
        if (!isValidName(variable.name))
            problems.append(problemAt(-1, QStringLiteral("badName"), {{QStringLiteral("name"), variable.name}}));
        else if (known.contains(variable.name))
            problems.append(problemAt(-1, QStringLiteral("nameTwice"), {{QStringLiteral("name"), variable.name}}));
        else if (variable.kind != ActionVariable::Kind::Ask && variable.values.isEmpty())
            problems.append(problemAt(-1, QStringLiteral("noValues"), {{QStringLiteral("name"), variable.name}}));
        known.insert(variable.name);
    }

    for (int i = 0; i < action.steps.size(); ++i) {
        const ActionStep &step = action.steps.at(i);
        const QVariantMap number{{QStringLiteral("step"), i + 1}};
        QString error;
        const auto split = CommandSafety::splitCommandLine(step.command, &error);
        if (step.command.trimmed().isEmpty() || (split && split->isEmpty())) {
            problems.append(problemAt(i, QStringLiteral("emptyStep"), number));
        } else if (!split) {
            problems.append(problemAt(i, QStringLiteral("unreadableStep"), number));
        } else if (CommandSafety::assess(*split).risk == CommandSafety::Risk::Blocked) {
            problems.append(problemAt(i, QStringLiteral("blockedStep"), {{QStringLiteral("step"), i + 1}, {QStringLiteral("command"), split->value(0)}}));
        }
        if (!step.forEach.isEmpty() && !known.contains(step.forEach))
            problems.append(problemAt(i, QStringLiteral("unknownList"), {{QStringLiteral("step"), i + 1}, {QStringLiteral("name"), step.forEach}}));
        for (const QString &name : namesUsed(step.command)) {
            const bool repeating = !step.forEach.isEmpty();
            if (known.contains(name) || (repeating && (name == QLatin1StringView("item") || name == QLatin1StringView("index"))))
                continue;
            problems.append(problemAt(i, QStringLiteral("unknownName"), {{QStringLiteral("step"), i + 1}, {QStringLiteral("name"), name}}));
        }
        if (!step.keepAs.isEmpty()) {
            if (!isValidName(step.keepAs))
                problems.append(problemAt(i, QStringLiteral("badName"), {{QStringLiteral("name"), step.keepAs}}));
            else if (builtInNames().contains(step.keepAs))
                problems.append(problemAt(i, QStringLiteral("nameTwice"), {{QStringLiteral("name"), step.keepAs}}));
            known.insert(step.keepAs); // later steps can use it
        }
    }
    return problems;
}

Values knownValues(const Action &action, const QHash<QString, QString> &answers)
{
    Values known;
    for (const ActionVariable &variable : action.variables) {
        if (variable.kind == ActionVariable::Kind::List)
            known.insert(variable.name, variable.values);
        else
            known.insert(variable.name, {answers.value(variable.name, variable.defaultValue)});
    }
    return known;
}

QList<CommandSafety::Assessment> risks(const Action &action, const Values &known)
{
    QList<CommandSafety::Assessment> assessed;
    for (const ActionStep &step : action.steps) {
        const std::optional<QStringList> split = words(step.command);
        if (!split) {
            assessed.append(CommandSafety::Assessment());
            continue;
        }
        QStringList filled;
        for (const QString &word : *split) {
            const QRegularExpressionMatch whole = placeholder().match(word);
            if (whole.hasMatch() && whole.capturedLength() == word.size() && known.contains(whole.captured(1))) {
                filled += known.value(whole.captured(1));
                continue;
            }
            QString one = word;
            auto matches = placeholder().globalMatch(word);
            QList<QRegularExpressionMatch> found;
            while (matches.hasNext())
                found.prepend(matches.next()); // from the end, so earlier positions stay right
            for (const QRegularExpressionMatch &match : std::as_const(found)) {
                const QStringList value = known.value(match.captured(1));
                one.replace(match.capturedStart(), match.capturedLength(), value.size() == 1 ? value.first() : QStringLiteral("x"));
            }
            filled.append(one);
        }
        assessed.append(CommandSafety::assess(filled));
    }
    return assessed;
}

std::optional<QList<QStringList>> expand(const ActionStep &step, const Values &values, ActionProblem *problem)
{
    const auto fail = [problem](const QString &key, const QVariantMap &params) -> std::optional<QList<QStringList>> {
        if (problem)
            *problem = problemAt(-1, key, params);
        return std::nullopt;
    };
    const std::optional<QStringList> split = words(step.command);
    if (!split || split->isEmpty())
        return fail(QStringLiteral("unreadableStep"), {});

    QList<Values> runs;
    if (step.forEach.isEmpty()) {
        runs.append(values);
    } else {
        if (!values.contains(step.forEach))
            return fail(QStringLiteral("unknownList"), {{QStringLiteral("name"), step.forEach}});
        const QStringList items = values.value(step.forEach);
        for (int i = 0; i < items.size(); ++i) {
            Values one = values;
            one.insert(QStringLiteral("item"), {items.at(i)});
            one.insert(QStringLiteral("index"), {QString::number(i + 1)});
            runs.append(one);
        }
    }

    QList<QStringList> commands;
    for (const Values &run : std::as_const(runs)) {
        QStringList arguments;
        for (const QString &word : *split) {
            const QRegularExpressionMatch whole = placeholder().match(word);
            if (whole.hasMatch() && whole.capturedLength() == word.size()) {
                // Standing alone: every item is an argument of its own (none for an empty list).
                const QString name = whole.captured(1);
                if (!run.contains(name))
                    return fail(QStringLiteral("unknownName"), {{QStringLiteral("name"), name}});
                arguments += run.value(name);
                continue;
            }
            QString filled;
            qsizetype from = 0;
            auto matches = placeholder().globalMatch(word);
            while (matches.hasNext()) {
                const QRegularExpressionMatch match = matches.next();
                const QString name = match.captured(1);
                if (!run.contains(name))
                    return fail(QStringLiteral("unknownName"), {{QStringLiteral("name"), name}});
                const QStringList value = run.value(name);
                if (value.size() != 1)
                    return fail(QStringLiteral("listInsideWord"), {{QStringLiteral("name"), name}});
                filled += word.mid(from, match.capturedStart() - from) + value.first();
                from = match.capturedEnd();
            }
            filled += word.mid(from);
            arguments.append(filled);
        }
        if (!arguments.isEmpty())
            commands.append(arguments);
    }
    return commands;
}

QStringList outputItems(const QByteArray &output)
{
    QStringList items;
    for (const QString &line : QString::fromUtf8(output).split(QLatin1Char('\n'))) {
        const QString trimmed = line.trimmed();
        if (!trimmed.isEmpty())
            items.append(trimmed);
    }
    return items;
}

QByteArray toJson(const Action &action)
{
    QJsonArray variables;
    for (const ActionVariable &variable : action.variables) {
        QJsonObject object{{QStringLiteral("name"), variable.name}, {QStringLiteral("kind"), kindText(variable.kind)}};
        if (!variable.question.isEmpty())
            object.insert(QStringLiteral("question"), variable.question);
        if (!variable.values.isEmpty())
            object.insert(QStringLiteral("values"), QJsonArray::fromStringList(variable.values));
        if (!variable.defaultValue.isEmpty())
            object.insert(QStringLiteral("default"), variable.defaultValue);
        variables.append(object);
    }
    QJsonArray steps;
    for (const ActionStep &step : action.steps) {
        QJsonObject object{{QStringLiteral("command"), step.command}};
        if (!step.forEach.isEmpty())
            object.insert(QStringLiteral("forEach"), step.forEach);
        if (!step.keepAs.isEmpty())
            object.insert(QStringLiteral("keepAs"), step.keepAs);
        if (step.when != ActionStep::When::Always)
            object.insert(QStringLiteral("when"), whenText(step.when));
        if (step.keepGoing)
            object.insert(QStringLiteral("keepGoing"), true);
        steps.append(object);
    }
    const QJsonObject object{{QStringLiteral("id"), action.id},
                             {QStringLiteral("name"), action.name},
                             {QStringLiteral("description"), action.description},
                             {QStringLiteral("author"), action.author},
                             {QStringLiteral("variables"), variables},
                             {QStringLiteral("steps"), steps}};
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

QString fileSuffix()
{
    return QStringLiteral("giteaseaction");
}

QString fileName(const Action &action)
{
    QString name = action.name.trimmed();
    static const QRegularExpression unusable(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]"));
    name.replace(unusable, QStringLiteral(" "));
    name = name.simplified();
    while (name.endsWith(QLatin1Char('.')))
        name.chop(1);
    if (name.isEmpty())
        name = QStringLiteral("action");
    return name.left(80).trimmed() + QLatin1Char('.') + fileSuffix();
}

std::optional<Action> fromFile(const QByteArray &json)
{
    std::optional<Action> action = fromJson(json);
    if (!action || action->name.trimmed().isEmpty() || action->steps.isEmpty())
        return std::nullopt;
    action->id.clear();
    return action;
}

std::optional<Action> fromJson(const QByteArray &json)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return std::nullopt;
    const QJsonObject object = document.object();
    Action action;
    action.id = object.value(QStringLiteral("id")).toString();
    action.name = object.value(QStringLiteral("name")).toString();
    action.description = object.value(QStringLiteral("description")).toString();
    action.author = object.value(QStringLiteral("author")).toString();
    if (action.id.isEmpty())
        return std::nullopt;
    for (const QJsonValue &value : object.value(QStringLiteral("variables")).toArray()) {
        const QJsonObject item = value.toObject();
        ActionVariable variable;
        variable.name = item.value(QStringLiteral("name")).toString();
        const QString kind = item.value(QStringLiteral("kind")).toString();
        variable.kind = kind == QLatin1StringView("choice") ? ActionVariable::Kind::Choice
                      : kind == QLatin1StringView("list")   ? ActionVariable::Kind::List
                                                            : ActionVariable::Kind::Ask;
        variable.question = item.value(QStringLiteral("question")).toString();
        variable.values = stringList(item.value(QStringLiteral("values")));
        variable.defaultValue = item.value(QStringLiteral("default")).toString();
        action.variables.append(variable);
    }
    for (const QJsonValue &value : object.value(QStringLiteral("steps")).toArray()) {
        const QJsonObject item = value.toObject();
        ActionStep step;
        step.command = item.value(QStringLiteral("command")).toString();
        step.forEach = item.value(QStringLiteral("forEach")).toString();
        step.keepAs = item.value(QStringLiteral("keepAs")).toString();
        const QString when = item.value(QStringLiteral("when")).toString();
        step.when = when == QLatin1StringView("ifWorked")   ? ActionStep::When::IfPreviousWorked
                  : when == QLatin1StringView("ifFailed")   ? ActionStep::When::IfPreviousFailed
                                                            : ActionStep::When::Always;
        step.keepGoing = item.value(QStringLiteral("keepGoing")).toBool();
        action.steps.append(step);
    }
    return action;
}

QString sharedPath(const QString &id)
{
    return QStringLiteral("actions/") + id + QStringLiteral(".json");
}

QList<Action> readAll(const QString &root)
{
    QList<Action> actions;
    const QDir folder(SharedRecords::settingsFile(root, QStringLiteral("actions")));
    for (const QString &name : folder.entryList({QStringLiteral("*.json")}, QDir::Files)) {
        QFile file(folder.filePath(name));
        if (!file.open(QIODevice::ReadOnly))
            continue;
        if (std::optional<Action> action = fromJson(file.readAll()))
            actions.append(*action);
    }
    std::sort(actions.begin(), actions.end(), [](const Action &a, const Action &b) {
        return QString::localeAwareCompare(a.name, b.name) < 0;
    });
    return actions;
}

} // namespace gitease::core::Actions
