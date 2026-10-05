#pragma once

#include <QString>
#include <QStringList>

#include <optional>

namespace gitease::core {

// Rules for the Help tab's Git console: people may type any git command, but GitEase first says what
// kind of command it is so nobody loses work by accident.
namespace CommandSafety {

enum class Risk {
    ReadOnly,  // only looks: runs right away
    Changes,   // changes the project: a safety backup is taken first
    Dangerous, // can throw work away or rewrite what others have: backup + typed confirmation
    Blocked,   // needs a terminal or an editor window, or is a separate program: not run here
};

struct Assessment {
    Risk risk = Risk::ReadOnly;
    QString explanation;  // plain words; empty for ReadOnly
    QString confirmWord;  // what to type for Dangerous commands (the command's name)
};

// Splits a typed command line like a shell would for simple cases: spaces separate arguments, "double"
// or 'single' quotes keep spaces. A leading "git" is dropped. nullopt (with `error`) on unbalanced quotes.
std::optional<QStringList> splitCommandLine(const QString &line, QString *error = nullptr);

/// The command line splitCommandLine() reads back as `arguments`: an argument with a space or a
/// quote is wrapped in double quotes, its own double quotes written as \".
QString joinCommandLine(const QStringList &arguments);

Assessment assess(const QStringList &arguments);

} // namespace CommandSafety
} // namespace gitease::core
