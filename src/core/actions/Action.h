#pragma once

#include "core/console/CommandSafety.h"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <optional>

namespace gitease::core {

/// A value an action works with (docs/15): asked for when it runs, picked from a list,
/// or a fixed list that a step repeats over. Written in commands as {name}.
struct ActionVariable {
    enum class Kind {
        Ask,    ///< asked for when the action runs, `defaultValue` filled in
        Choice, ///< one of `values`, picked when the action runs
        List,   ///< all of `values`; a step can repeat over them, or put them all in one command
    };
    QString name;
    Kind kind = Kind::Ask;
    QString question;     ///< what the person is asked (Ask, Choice); the name when empty
    QStringList values;   ///< Choice: the choices; List: the items
    QString defaultValue; ///< Ask: filled in already

    bool operator==(const ActionVariable &) const = default;
};

/// One git command of an action, with the {names} it uses.
struct ActionStep {
    enum class When {
        Always,         ///< whatever happened before
        IfPreviousWorked,
        IfPreviousFailed,
    };
    QString command;   ///< "fetch --prune {server}", with or without the leading "git"
    QString forEach;   ///< a list (or a kept result) this step runs once per item of, as {item}; empty: once
    QString keepAs;    ///< a name its output is kept under, one item per line; empty: not kept
    When when = When::Always;
    bool keepGoing = false; ///< a failure here doesn't stop the action

    bool operator==(const ActionStep &) const = default;
};

/// A chain of git commands someone saved under a name, shared with the team (docs/15).
struct Action {
    QString id;
    QString name;
    QString description;
    QString author;
    QList<ActionVariable> variables;
    QList<ActionStep> steps;

    bool operator==(const Action &) const = default;
};

/// Something wrong with an action, as a wording key (actions.problem.*) and its named values.
struct ActionProblem {
    QString key;
    QVariantMap params;
    int step = -1; ///< the step it is about, from 0; -1 for the action as a whole

    bool operator==(const ActionProblem &) const = default;
};

/// What one command of a running action did, for the Actions screen to show as it happens.
struct ActionOutput {
    int step = -1;           ///< from 0
    QStringList arguments;   ///< as run, without "git"
    QByteArray output;       ///< git's own output and messages together
    bool failed = false;
    bool skipped = false;    ///< not run: its "only if" did not hold, or it repeats over nothing
};

namespace Actions {

/// Every value by name; a single value is a list of one.
using Values = QHash<QString, QStringList>;

/// The values GitEase fills in by itself, by name: version and versions (shared names), branch and branches
/// (this computer's copies, gitease/<you>/<version>), changedFiles, today, me, email, server, snapshot. A step repeating over a list also has item and index.
const QStringList &builtInNames();

/// Whether `name` can name a variable or a kept result: a letter, then letters, digits or "_".
bool isValidName(const QString &name);

/// The {names} `command` uses, in order, each once.
QStringList namesUsed(const QString &command);

/// What is wrong with `action` before it runs: no name or steps, an empty or unreadable command, a
/// command GitEase can't run here, a name used twice or not known where it is used.
QList<ActionProblem> check(const Action &action);

/// The values known before the action runs: its fixed lists, and `answers` (or the value's starting
/// answer) for every value it asks for. GitEase's own values and kept outputs come only while it runs.
Values knownValues(const Action &action, const QHash<QString, QString> &answers);

/// How risky each step's command is (CommandSafety), by step, with `known` filled in as it will run
/// (an answer stays one word, a list standing alone gives one word per item); any other {name} counts
/// as a plain word.
QList<CommandSafety::Assessment> risks(const Action &action, const Values &known = {});

/// The git arguments `step` runs with `values`: one list per run (one per item when it repeats).
/// A {name} standing alone takes every item of a list as its own argument; inside a word it must be
/// a single value. nullopt with `problem` set when that can't be done.
std::optional<QList<QStringList>> expand(const ActionStep &step, const Values &values, ActionProblem *problem = nullptr);

/// A step's output as a kept list: one item per non-empty line, trimmed.
QStringList outputItems(const QByteArray &output);

QByteArray toJson(const Action &action);
/// The action `json` holds; nullopt when it isn't one.
std::optional<Action> fromJson(const QByteArray &json);

/// The ending of an action saved as a file of its own, to hand to someone outside the project.
QString fileSuffix();
/// A name for the file `action` is saved as: its name without what a file name can't hold, and the ending.
QString fileName(const Action &action);
/// The action a file made with toJson() holds, as a new one (no id, so saving it adds it to the
/// project rather than replacing one); nullopt when it isn't an action, or has no name or no steps.
std::optional<Action> fromFile(const QByteArray &json);

/// Where an action lives in the shared history: actions/<id>.json.
QString sharedPath(const QString &id);
/// Every action in the project at `root`, by name, from the local copy of the shared history.
QList<Action> readAll(const QString &root);

} // namespace Actions
} // namespace gitease::core
