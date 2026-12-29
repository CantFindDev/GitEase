#include "core/console/CommandSafety.h"
#include "core/i18n/Localization.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace gitease::core::CommandSafety {
namespace {

bool hasAny(const QStringList &arguments, std::initializer_list<const char *> flags)
{
    return std::any_of(arguments.cbegin(), arguments.cend(), [&flags](const QString &argument) {
        return std::any_of(flags.begin(), flags.end(), [&argument](const char *flag) {
            const QLatin1StringView name(flag);
            // "--force" also matches "--force-with-lease" style variants given as "--force*".
            if (name.endsWith(QLatin1Char('*')))
                return argument.startsWith(name.chopped(1));
            return argument == name;
        });
    });
}

// Short flags can be combined: "-fd" contains "f".
bool hasShortFlag(const QStringList &arguments, QChar flag)
{
    return std::any_of(arguments.cbegin(), arguments.cend(), [flag](const QString &argument) {
        return argument.size() > 1 && argument.startsWith(QLatin1Char('-')) && !argument.startsWith(QLatin1StringView("--"))
               && argument.mid(1).contains(flag);
    });
}

/// Whether an argument is the long option `option`, also shortened the way git accepts it ("--upload" for
/// "--upload-pack") or with a value after "=".
bool hasLongOption(const QStringList &arguments, QLatin1StringView option)
{
    return std::any_of(arguments.cbegin(), arguments.cend(), [option](const QString &argument) {
        const QString name = argument.section(QLatin1Char('='), 0, 0);
        return name.size() > 2 && option.startsWith(name);
    });
}

/// Whether the command makes git start a program its writer chose, now or through a setting it leaves
/// behind. Shared Actions are written by other people, so these are never "only looks".
bool startsAnotherProgram(const QString &command, const QStringList &rest)
{
    for (const char *option : {"--upload-pack", "--receive-pack", "--exec", "--open-files-in-pager"}) {
        if (hasLongOption(rest, QLatin1StringView(option)))
            return true;
    }
    if (command == QLatin1StringView("grep"))
        return hasShortFlag(rest, QLatin1Char('O'));
    if (command == QLatin1StringView("submodule"))
        return rest.contains(QLatin1StringView("foreach"));
    if (command == QLatin1StringView("bisect"))
        return rest.contains(QLatin1StringView("run"));
    if (command == QLatin1StringView("clone") || command == QLatin1StringView("init"))
        return hasShortFlag(rest, QLatin1Char('u')) || hasShortFlag(rest, QLatin1Char('c'))
               || hasLongOption(rest, QLatin1StringView("--config")) || hasLongOption(rest, QLatin1StringView("--template"));
    if (command == QLatin1StringView("config")) {
        static const QRegularExpression runsAProgram(
            QStringLiteral("^(alias\\..+|pager\\..+|core\\.(askpass|editor|fsmonitor|gitproxy|hookspath|pager|sshcommand)|sequence\\.editor"
                           "|.+\\.(clean|smudge|process|driver|textconv|command|cmd|path|program|helper|uploadpack|receivepack))$"),
            QRegularExpression::CaseInsensitiveOption);
        return std::any_of(rest.cbegin(), rest.cend(), [](const QString &argument) { return runsAProgram.match(argument).hasMatch(); });
    }
    return false;
}

Assessment readOnly()
{
    return {Risk::ReadOnly, {}, {}};
}

Assessment changes(const QString &explanation)
{
    return {Risk::Changes, explanation, {}};
}

Assessment dangerous(const QString &command, const QString &explanation)
{
    return {Risk::Dangerous, explanation, command};
}

Assessment blocked(const QString &explanation)
{
    return {Risk::Blocked, explanation, {}};
}

} // namespace

QString joinCommandLine(const QStringList &arguments)
{
    QStringList parts;
    parts.reserve(arguments.size());
    for (const QString &argument : arguments) {
        const bool plain = !argument.isEmpty()
            && std::none_of(argument.cbegin(), argument.cend(), [](QChar c) {
                   return c.isSpace() || c == QLatin1Char('"') || c == QLatin1Char('\'');
               });
        if (plain) {
            parts.append(argument);
            continue;
        }
        QString quoted = argument;
        quoted.replace(QLatin1Char('"'), QStringLiteral("\\\""));
        parts.append(QLatin1Char('"') + quoted + QLatin1Char('"'));
    }
    return parts.join(QLatin1Char(' '));
}

std::optional<QStringList> splitCommandLine(const QString &line, QString *error)
{
    QStringList arguments;
    QString current;
    bool inArgument = false;
    QChar quote;
    for (qsizetype i = 0; i < line.size(); ++i) {
        const QChar c = line.at(i);
        if (!quote.isNull()) {
            if (c == quote) {
                quote = QChar();
            } else if (c == QLatin1Char('\\') && quote == QLatin1Char('"') && i + 1 < line.size() && line.at(i + 1) == QLatin1Char('"')) {
                current += QLatin1Char('"');
                ++i;
            } else {
                current += c;
            }
            continue;
        }
        if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
            quote = c;
            inArgument = true;
        } else if (c.isSpace()) {
            if (inArgument)
                arguments.append(current);
            current.clear();
            inArgument = false;
        } else {
            current += c;
            inArgument = true;
        }
    }
    if (!quote.isNull()) {
        if (error)
            *error = L(QStringLiteral("console.quoteNotClosed"), {{QStringLiteral("quote"), quote}});
        return std::nullopt;
    }
    if (inArgument)
        arguments.append(current);
    if (!arguments.isEmpty() && arguments.first().compare(QLatin1StringView("git"), Qt::CaseInsensitive) == 0)
        arguments.removeFirst();
    return arguments;
}

Assessment assess(const QStringList &arguments)
{
    // Skip harmless global options such as "--no-pager" to find the command itself. The others can point git at
    // another folder, other settings or other programs ("-C", "--git-dir", "--config-env", "--exec-path").
    static const QSet<QString> harmlessGlobals{QStringLiteral("--no-pager"), QStringLiteral("-P"), QStringLiteral("--no-optional-locks"),
                                               QStringLiteral("--literal-pathspecs"), QStringLiteral("--version"), QStringLiteral("--help")};
    qsizetype commandIndex = 0;
    while (commandIndex < arguments.size() && arguments[commandIndex].startsWith(QLatin1Char('-'))) {
        if (!harmlessGlobals.contains(arguments[commandIndex]))
            return blocked(L(QStringLiteral("console.risk.globalOptionsLikeC")));
        ++commandIndex;
    }
    if (commandIndex >= arguments.size())
        return blocked(L(QStringLiteral("console.typeACommand")));
    const QString command = arguments[commandIndex];
    const QStringList rest = arguments.mid(commandIndex + 1);
    const QString sub = rest.isEmpty() ? QString() : rest.first();

    static const QSet<QString> separatePrograms{
        QStringLiteral("gui"), QStringLiteral("gitk"), QStringLiteral("citool"), QStringLiteral("difftool"),
        QStringLiteral("mergetool"), QStringLiteral("daemon"), QStringLiteral("instaweb"), QStringLiteral("send-email"),
        QStringLiteral("credential"), QStringLiteral("credential-store"), QStringLiteral("credential-cache"),
        QStringLiteral("shell"), QStringLiteral("web--browse"), QStringLiteral("imap-send"), QStringLiteral("p4"),
        QStringLiteral("svn"), QStringLiteral("cvsserver")};
    if (separatePrograms.contains(command))
        return blocked(L(QStringLiteral("console.risk.commandOpensOwnWindow")));
    if (hasAny(rest, {"-i", "--interactive", "-p", "--patch", "--edit", "-e"}) && command != QLatin1StringView("log")
        && command != QLatin1StringView("show") && command != QLatin1StringView("diff") && command != QLatin1StringView("grep")
        && command != QLatin1StringView("config") && command != QLatin1StringView("stash") && command != QLatin1StringView("blame")) {
        return blocked(L(QStringLiteral("console.risk.interactiveOptionsNeedTerminal")));
    }
    if (command == QLatin1StringView("config") && hasAny(rest, {"-e", "--edit"}))
        return blocked(L(QStringLiteral("console.risk.openingSettingsFileEditor")));

    static const QSet<QString> lookOnly{
        QStringLiteral("status"), QStringLiteral("log"), QStringLiteral("show"), QStringLiteral("ls-files"),
        QStringLiteral("ls-tree"), QStringLiteral("ls-remote"), QStringLiteral("cat-file"), QStringLiteral("rev-parse"),
        QStringLiteral("rev-list"), QStringLiteral("describe"), QStringLiteral("blame"), QStringLiteral("annotate"),
        QStringLiteral("shortlog"), QStringLiteral("grep"), QStringLiteral("count-objects"), QStringLiteral("fsck"),
        QStringLiteral("version"), QStringLiteral("help"), QStringLiteral("whatchanged"), QStringLiteral("for-each-ref"),
        QStringLiteral("check-ignore"), QStringLiteral("check-attr"), QStringLiteral("name-rev"), QStringLiteral("merge-base"),
        QStringLiteral("show-ref"), QStringLiteral("var"), QStringLiteral("diff-tree"), QStringLiteral("diff-files"),
        QStringLiteral("diff-index"), QStringLiteral("range-diff"), QStringLiteral("cherry"), QStringLiteral("show-branch"),
        QStringLiteral("verify-commit"), QStringLiteral("verify-tag"), QStringLiteral("check-ref-format"), QStringLiteral("bugreport")};
    const bool runsAnother = startsAnotherProgram(command, rest);
    if (runsAnother && command != QLatin1StringView("config"))
        return dangerous(command, L(QStringLiteral("console.risk.startsAnotherProgram")));
    if (lookOnly.contains(command) || command == QLatin1StringView("diff"))
        return hasLongOption(rest, QLatin1StringView("--output")) ? changes(L(QStringLiteral("console.risk.writesComparisonIntoFile"))) : readOnly();
    if (command == QLatin1StringView("config")) {
        const bool reading = rest.isEmpty() || hasAny(rest, {"--get", "--get-all", "--get-regexp", "--list", "-l", "--show-origin",
                                                             "--show-scope", "--get-urlmatch", "--name-only"})
                             || (rest.size() == 1 && !rest.first().startsWith(QLatin1Char('-')));
        if (reading)
            return readOnly();
        return runsAnother ? dangerous(command, L(QStringLiteral("console.risk.startsAnotherProgram")))
                           : changes(L(QStringLiteral("console.risk.changesGitSetting")));
    }
    if (command == QLatin1StringView("reflog"))
        return sub == QLatin1StringView("expire") || sub == QLatin1StringView("delete")
                   ? dangerous(command, L(QStringLiteral("console.risk.forgetsGitsRecordEarlier")))
                   : readOnly();
    if (command == QLatin1StringView("stash")) {
        if (rest.isEmpty() || sub == QLatin1StringView("list") || sub == QLatin1StringView("show"))
            return rest.isEmpty() ? changes(L(QStringLiteral("console.risk.putsUnsavedChangesAside"))) : readOnly();
        if (sub == QLatin1StringView("drop") || sub == QLatin1StringView("clear"))
            return dangerous(command, L(QStringLiteral("console.risk.throwsAwayWorkWas")));
        return changes(L(QStringLiteral("console.risk.changesUnsavedWork")));
    }
    if (command == QLatin1StringView("branch")) {
        if (hasAny(rest, {"-D"}) || (hasAny(rest, {"-d", "--delete"}) && hasAny(rest, {"-f", "--force"})))
            return dangerous(command, L(QStringLiteral("console.risk.deletesVersionEvenIf")));
        if (hasAny(rest, {"-f", "--force"}) || hasAny(rest, {"-M", "-C"}))
            return dangerous(command, L(QStringLiteral("console.risk.overwriteExistingVersion")));
        const bool listing = rest.isEmpty() || hasAny(rest, {"-a", "--all", "-r", "--remotes", "-v", "-vv", "--verbose", "--list", "-l",
                                                              "--contains", "--merged", "--no-merged", "--show-current", "--points-at"});
        return listing ? readOnly() : changes(L(QStringLiteral("console.risk.createsRenamesDeletesVersion")));
    }
    if (command == QLatin1StringView("tag")) {
        if (hasAny(rest, {"-d", "--delete", "-f", "--force"}))
            return dangerous(command, L(QStringLiteral("console.risk.deletesMovesTag")));
        return rest.isEmpty() || hasAny(rest, {"-l", "--list", "-n", "--contains", "--points-at"}) ? readOnly()
                                                                                                  : changes(L(QStringLiteral("console.risk.createsTag")));
    }
    if (command == QLatin1StringView("remote")) {
        if (rest.isEmpty() || sub == QLatin1StringView("-v") || sub == QLatin1StringView("show") || sub == QLatin1StringView("get-url"))
            return readOnly();
        if (sub == QLatin1StringView("remove") || sub == QLatin1StringView("rm"))
            return dangerous(command, L(QStringLiteral("console.risk.disconnectsProjectOnlineCopy")));
        return changes(L(QStringLiteral("console.risk.changesWhereProjectShared")));
    }
    if (command == QLatin1StringView("lfs")) {
        if (sub == QLatin1StringView("ls-files") || sub == QLatin1StringView("locks") || sub == QLatin1StringView("status")
            || sub == QLatin1StringView("env") || sub == QLatin1StringView("version") || sub.isEmpty())
            return readOnly();
        return changes(L(QStringLiteral("console.risk.changesHowLargeFiles")));
    }
    if (command == QLatin1StringView("push")) {
        if (hasAny(rest, {"-f", "--force*", "--mirror", "--delete", "-d", "--prune"}) || hasShortFlag(rest, QLatin1Char('f'))
            || std::any_of(rest.cbegin(), rest.cend(), [](const QString &argument) {
                   return argument.startsWith(QLatin1Char('+')) || argument.startsWith(QLatin1Char(':'));
               })) {
            return dangerous(command, L(QStringLiteral("console.risk.overwriteDeleteWhatOthers")));
        }
        return changes(L(QStringLiteral("console.risk.uploadsOnlineCopy")));
    }
    if (command == QLatin1StringView("reset")) {
        if (hasAny(rest, {"--hard", "--merge", "--keep"}))
            return dangerous(command, L(QStringLiteral("console.risk.resetHard")));
        return changes(L(QStringLiteral("console.risk.movesVersionUnStages")));
    }
    if (command == QLatin1StringView("clean"))
        return dangerous(command, L(QStringLiteral("console.risk.permanentlyDeletesNewFiles")));
    if (command == QLatin1StringView("checkout")) {
        if (hasAny(rest, {"-f", "--force", "--", "."}) || hasShortFlag(rest, QLatin1Char('f')))
            return dangerous(command, L(QStringLiteral("console.risk.throwAwayUnsavedChanges")));
        return changes(L(QStringLiteral("console.risk.switchesVersionsChangesFiles")));
    }
    if (command == QLatin1StringView("restore")) {
        if (hasAny(rest, {"--staged", "-S"}) && !hasAny(rest, {"--worktree", "-W"}))
            return changes(L(QStringLiteral("console.risk.unStagesChangesFiles")));
        return dangerous(command, L(QStringLiteral("console.risk.discardNamedFiles")));
    }
    if (command == QLatin1StringView("switch"))
        return hasAny(rest, {"-f", "--force", "--discard-changes"}) || hasShortFlag(rest, QLatin1Char('f'))
                   ? dangerous(command, L(QStringLiteral("console.risk.switchesVersionsThrowsAway")))
                   : changes(L(QStringLiteral("console.risk.switchesAnotherVersion")));
    if (command == QLatin1StringView("rm"))
        return hasAny(rest, {"--cached"}) ? changes(L(QStringLiteral("console.risk.stopsTrackingFilesBut")))
                                          : dangerous(command, L(QStringLiteral("console.risk.deletesFilesFolder")));
    if (command == QLatin1StringView("commit"))
        return hasAny(rest, {"--amend"}) ? dangerous(command, L(QStringLiteral("console.risk.replacesLastSnapshotIf")))
                                         : changes(L(QStringLiteral("console.risk.savesSnapshot")));
    if (command == QLatin1StringView("rebase"))
        return sub == QLatin1StringView("--abort") ? changes(L(QStringLiteral("console.risk.cancelsUnfinishedRebase")))
                                                  : dangerous(command, L(QStringLiteral("console.risk.rewritesSnapshotsUploadedSnapshots")));
    static const QSet<QString> rewriting{QStringLiteral("filter-branch"), QStringLiteral("filter-repo"), QStringLiteral("replace"),
                                         QStringLiteral("prune"), QStringLiteral("update-ref"), QStringLiteral("symbolic-ref"),
                                         QStringLiteral("read-tree"), QStringLiteral("worktree")};
    if (rewriting.contains(command))
        return dangerous(command, L(QStringLiteral("console.risk.worksOnGitsInternals")));
    if (command == QLatin1StringView("gc"))
        return hasAny(rest, {"--prune=now", "--prune=all", "--aggressive"}) ? dangerous(command, L(QStringLiteral("console.risk.permanentlyRemovesUnreachableSnapshots")))
                                                                           : changes(L(QStringLiteral("console.risk.tidiesUpGitsStorage")));
    return changes(L(QStringLiteral("console.risk.mayChangeProject")));
}

} // namespace gitease::core::CommandSafety
