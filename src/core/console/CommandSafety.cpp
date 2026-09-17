#include "core/console/CommandSafety.h"

#include <QCoreApplication>
#include <QSet>

#include <algorithm>

namespace gitease::core::CommandSafety {
namespace {

QString text(const char *source)
{
    return QCoreApplication::translate("CommandSafety", source);
}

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
            *error = text("A quote isn't closed. Add the missing %1.").arg(quote);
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
    // Skip global options such as "-C dir" or "--no-pager" to find the command itself.
    qsizetype commandIndex = 0;
    while (commandIndex < arguments.size() && arguments[commandIndex].startsWith(QLatin1Char('-'))) {
        const QString &option = arguments[commandIndex];
        if (option == QLatin1StringView("-C") || option == QLatin1StringView("-c"))
            return blocked(text("Global options like -C and -c aren't supported here. The console always works in this project."));
        ++commandIndex;
    }
    if (commandIndex >= arguments.size())
        return blocked(text("Type a git command, for example: status"));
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
        return blocked(text("This command opens its own window or waits for typing, which doesn't work here."));
    if (hasAny(rest, {"-i", "--interactive", "-p", "--patch", "--edit", "-e"}) && command != QLatin1StringView("log")
        && command != QLatin1StringView("show") && command != QLatin1StringView("diff") && command != QLatin1StringView("grep")
        && command != QLatin1StringView("config") && command != QLatin1StringView("stash") && command != QLatin1StringView("blame")) {
        return blocked(text("Interactive options need a terminal. Use GitEase's own buttons, or a terminal, for this."));
    }
    if (command == QLatin1StringView("config") && hasAny(rest, {"-e", "--edit"}))
        return blocked(text("Opening the settings file in an editor doesn't work here."));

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
    if (lookOnly.contains(command))
        return readOnly();
    if (command == QLatin1StringView("diff"))
        return hasAny(rest, {"--output*"}) ? changes(text("This writes the comparison into a file.")) : readOnly();
    if (command == QLatin1StringView("config")) {
        const bool reading = rest.isEmpty() || hasAny(rest, {"--get", "--get-all", "--get-regexp", "--list", "-l", "--show-origin",
                                                             "--show-scope", "--get-urlmatch", "--name-only"})
                             || (rest.size() == 1 && !rest.first().startsWith(QLatin1Char('-')));
        return reading ? readOnly() : changes(text("This changes a Git setting."));
    }
    if (command == QLatin1StringView("reflog"))
        return sub == QLatin1StringView("expire") || sub == QLatin1StringView("delete")
                   ? dangerous(command, text("This forgets Git's record of earlier states, which is how lost work is found again."))
                   : readOnly();
    if (command == QLatin1StringView("stash")) {
        if (rest.isEmpty() || sub == QLatin1StringView("list") || sub == QLatin1StringView("show"))
            return rest.isEmpty() ? changes(text("This puts your unsaved changes aside.")) : readOnly();
        if (sub == QLatin1StringView("drop") || sub == QLatin1StringView("clear"))
            return dangerous(command, text("This throws away work that was put aside with git stash."));
        return changes(text("This changes your unsaved work."));
    }
    if (command == QLatin1StringView("branch")) {
        if (hasAny(rest, {"-D"}) || (hasAny(rest, {"-d", "--delete"}) && hasAny(rest, {"-f", "--force"})))
            return dangerous(command, text("This deletes a version even if its snapshots aren't anywhere else."));
        if (hasAny(rest, {"-f", "--force"}) || hasAny(rest, {"-M", "-C"}))
            return dangerous(command, text("This can overwrite an existing version."));
        const bool listing = rest.isEmpty() || hasAny(rest, {"-a", "--all", "-r", "--remotes", "-v", "-vv", "--verbose", "--list", "-l",
                                                              "--contains", "--merged", "--no-merged", "--show-current", "--points-at"});
        return listing ? readOnly() : changes(text("This creates, renames or deletes a version."));
    }
    if (command == QLatin1StringView("tag")) {
        if (hasAny(rest, {"-d", "--delete", "-f", "--force"}))
            return dangerous(command, text("This deletes or moves a tag."));
        return rest.isEmpty() || hasAny(rest, {"-l", "--list", "-n", "--contains", "--points-at"}) ? readOnly()
                                                                                                  : changes(text("This creates a tag."));
    }
    if (command == QLatin1StringView("remote")) {
        if (rest.isEmpty() || sub == QLatin1StringView("-v") || sub == QLatin1StringView("show") || sub == QLatin1StringView("get-url"))
            return readOnly();
        if (sub == QLatin1StringView("remove") || sub == QLatin1StringView("rm"))
            return dangerous(command, text("This disconnects the project from its online copy."));
        return changes(text("This changes where the project is shared online."));
    }
    if (command == QLatin1StringView("lfs")) {
        if (sub == QLatin1StringView("ls-files") || sub == QLatin1StringView("locks") || sub == QLatin1StringView("status")
            || sub == QLatin1StringView("env") || sub == QLatin1StringView("version") || sub.isEmpty())
            return readOnly();
        return changes(text("This changes how large files are stored."));
    }
    if (command == QLatin1StringView("push")) {
        if (hasAny(rest, {"-f", "--force*", "--mirror", "--delete", "-d", "--prune"}) || hasShortFlag(rest, QLatin1Char('f'))
            || std::any_of(rest.cbegin(), rest.cend(), [](const QString &argument) {
                   return argument.startsWith(QLatin1Char('+')) || argument.startsWith(QLatin1Char(':'));
               })) {
            return dangerous(command, text("This can overwrite or delete what others uploaded. GitEase's Sync never does this."));
        }
        return changes(text("This uploads to the online copy."));
    }
    if (command == QLatin1StringView("reset")) {
        if (hasAny(rest, {"--hard", "--merge", "--keep"}))
            return dangerous(command, text("This throws away unsaved changes and can move the version back, hiding newer snapshots."));
        return changes(text("This moves the version or un-stages changes. Snapshots may seem to disappear (they can be found again)."));
    }
    if (command == QLatin1StringView("clean"))
        return dangerous(command, text("This permanently deletes new files that were never saved in a snapshot."));
    if (command == QLatin1StringView("checkout")) {
        if (hasAny(rest, {"-f", "--force", "--", "."}) || hasShortFlag(rest, QLatin1Char('f')))
            return dangerous(command, text("This can throw away unsaved changes in your files."));
        return changes(text("This switches versions or changes files."));
    }
    if (command == QLatin1StringView("restore")) {
        if (hasAny(rest, {"--staged", "-S"}) && !hasAny(rest, {"--worktree", "-W"}))
            return changes(text("This un-stages changes; your files stay as they are."));
        return dangerous(command, text("This throws away unsaved changes in the files you name."));
    }
    if (command == QLatin1StringView("switch"))
        return hasAny(rest, {"-f", "--force", "--discard-changes"}) || hasShortFlag(rest, QLatin1Char('f'))
                   ? dangerous(command, text("This switches versions and throws away unsaved changes."))
                   : changes(text("This switches to another version."));
    if (command == QLatin1StringView("rm"))
        return hasAny(rest, {"--cached"}) ? changes(text("This stops tracking files but leaves them on disk."))
                                          : dangerous(command, text("This deletes files from your folder."));
    if (command == QLatin1StringView("commit"))
        return hasAny(rest, {"--amend"}) ? dangerous(command, text("This replaces the last snapshot. If it was already uploaded, "
                                                                   "your team's copies no longer match."))
                                         : changes(text("This saves a snapshot."));
    if (command == QLatin1StringView("rebase"))
        return sub == QLatin1StringView("--abort") ? changes(text("This cancels an unfinished rebase."))
                                                  : dangerous(command, text("This rewrites snapshots. Uploaded snapshots rewritten this way "
                                                                            "no longer match your team's copies."));
    static const QSet<QString> rewriting{QStringLiteral("filter-branch"), QStringLiteral("filter-repo"), QStringLiteral("replace"),
                                         QStringLiteral("prune"), QStringLiteral("update-ref"), QStringLiteral("symbolic-ref"),
                                         QStringLiteral("read-tree"), QStringLiteral("worktree")};
    if (rewriting.contains(command))
        return dangerous(command, text("This works on Git's internals and can make snapshots or versions disappear."));
    if (command == QLatin1StringView("gc"))
        return hasAny(rest, {"--prune=now", "--prune=all", "--aggressive"}) ? dangerous(command, text("This permanently removes unreachable snapshots right away."))
                                                                           : changes(text("This tidies up Git's storage."));
    return changes(text("This may change the project."));
}

} // namespace gitease::core::CommandSafety
