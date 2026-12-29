#include "core/log/Log.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextStream>

namespace gitease::core {

Q_LOGGING_CATEGORY(logGit, "gitease.git")
Q_LOGGING_CATEGORY(logUi, "gitease.ui")
Q_LOGGING_CATEGORY(logBackup, "gitease.backup")
Q_LOGGING_CATEGORY(logNotes, "gitease.notes")
Q_LOGGING_CATEGORY(logLfs, "gitease.lfs")
Q_LOGGING_CATEGORY(logNet, "gitease.net")
Q_LOGGING_CATEGORY(logAgent, "gitease.agent")

namespace Log {
namespace {

// Everything the writer needs, behind one mutex: Qt calls the handler from whatever thread logged.
struct Writer {
    QMutex mutex;
    QFile file;
    QString folder;
    QtMsgType level = QtDebugMsg;
    QtMessageHandler previous = nullptr;
    bool running = false;
};

Writer &writer()
{
    static Writer shared;
    return shared;
}

int rank(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg:
        return 0;
    case QtInfoMsg:
        return 1;
    case QtWarningMsg:
        return 2;
    case QtCriticalMsg:
        return 3;
    case QtFatalMsg:
        return 4;
    }
    return 1;
}

QLatin1StringView shortName(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg:
        return QLatin1StringView("DEBUG");
    case QtInfoMsg:
        return QLatin1StringView("INFO ");
    case QtWarningMsg:
        return QLatin1StringView("WARN ");
    case QtCriticalMsg:
        return QLatin1StringView("ERROR");
    case QtFatalMsg:
        return QLatin1StringView("FATAL");
    }
    return QLatin1StringView("INFO ");
}

// Keeps the last `keepRuns` logs as gitease-1.log (newest) upward, and starts a fresh one.
void rotate(const QDir &dir, int keepRuns)
{
    const QString current = dir.filePath(QStringLiteral("gitease.log"));
    if (!QFileInfo::exists(current))
        return;
    dir.exists(); // silence unused warnings on some compilers when the loop below is empty
    for (int index = keepRuns; index >= 1; --index) {
        const QString older = dir.filePath(QStringLiteral("gitease-%1.log").arg(index));
        if (index == keepRuns) {
            QFile::remove(older);
            continue;
        }
        QFile::rename(older, dir.filePath(QStringLiteral("gitease-%1.log").arg(index + 1)));
    }
    QFile::rename(current, dir.filePath(QStringLiteral("gitease-1.log")));
}

void write(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    Writer &state = writer();
    QMutexLocker locked(&state.mutex);
    if (!state.running || !state.file.isOpen())
        return;
    if (rank(type) < rank(state.level))
        return;

    // Within one long run the file still must not grow without bound.
    if (state.file.size() > kMaxBytes) {
        state.file.close();
        const QDir dir(state.folder);
        rotate(dir, 5);
        state.file.setFileName(dir.filePath(QStringLiteral("gitease.log")));
        if (!state.file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            return;
    }

    QTextStream out(&state.file);
    out << QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")) << ' '
        << shortName(type) << ' '
        << (context.category ? QLatin1StringView(context.category) : QLatin1StringView("default")) << "  "
        << redact(message) << '\n';
    out.flush(); // a crash must not take the last lines with it
}

void handler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    write(type, context, message);
    Writer &state = writer();
    if (state.previous)
        state.previous(type, context, message); // keep the IDE console working too
}

} // namespace

bool start(const QString &folder, int keepRuns)
{
    Writer &state = writer();
    QMutexLocker locked(&state.mutex);
    if (state.running)
        return true;

    const QString where = folder.isEmpty()
        ? QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("logs"))
        : folder;
    QDir dir(where);
    if (!dir.exists() && !QDir().mkpath(where))
        return false;

    rotate(dir, keepRuns);
    state.file.setFileName(dir.filePath(QStringLiteral("gitease.log")));
    if (!state.file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return false;

    state.folder = where;
    state.running = true;
    state.previous = qInstallMessageHandler(handler);
    return true;
}

void stop()
{
    Writer &state = writer();
    QMutexLocker locked(&state.mutex);
    if (!state.running)
        return;
    qInstallMessageHandler(state.previous);
    state.previous = nullptr;
    state.file.close();
    state.running = false;
}

QString currentFile()
{
    Writer &state = writer();
    QMutexLocker locked(&state.mutex);
    return state.running ? state.file.fileName() : QString();
}

QString folder()
{
    Writer &state = writer();
    QMutexLocker locked(&state.mutex);
    return state.folder;
}

void setLevel(QtMsgType newLevel)
{
    Writer &state = writer();
    QMutexLocker locked(&state.mutex);
    state.level = newLevel;
}

QtMsgType level()
{
    Writer &state = writer();
    QMutexLocker locked(&state.mutex);
    return state.level;
}

bool levelFromName(const QString &name, QtMsgType *out)
{
    static const QHash<QString, QtMsgType> names{
        {QStringLiteral("debug"), QtDebugMsg},
        {QStringLiteral("info"), QtInfoMsg},
        {QStringLiteral("warning"), QtWarningMsg},
        {QStringLiteral("error"), QtCriticalMsg},
    };
    const auto at = names.constFind(name.trimmed().toLower());
    if (at == names.constEnd())
        return false;
    if (out)
        *out = *at;
    return true;
}

QString redact(QString text)
{
    static const QString marker = QStringLiteral("<hidden>");

    // A token in a URL: https://someone:secret@host/... — the password half only.
    static const QRegularExpression inUrl(
        QStringLiteral("(//[^/\\s:@]+):([^/\\s@]+)@"));
    text.replace(inUrl, QStringLiteral("\\1:") + marker + QStringLiteral("@"));

    // Anything named like a secret, however it is written: token=..., "password": "...", -p ...
    static const QRegularExpression named(
        QStringLiteral("((?:password|passwd|token|secret|api[_-]?key|authorization|bearer)"
                       // An optional scheme word, so "Authorization: Bearer <token>" hides the
                       // token rather than the word "Bearer".
                       "\"?\\s*[=:]\\s*(?:bearer\\s+|basic\\s+|token\\s+)?\"?)([^\\s\"',;]+)"),
        QRegularExpression::CaseInsensitiveOption);
    text.replace(named, QStringLiteral("\\1") + marker);

    // The shapes GitHub's and GitLab's own tokens have, in case one turns up with no label at all.
    static const QRegularExpression looksLikeToken(
        QStringLiteral("\\b(gh[pousr]_[A-Za-z0-9]{16,}|github_pat_[A-Za-z0-9_]{20,}|gl(?:pat|oas|dt|rt|ptt)-[A-Za-z0-9_\\-]{16,})\\b"));
    text.replace(looksLikeToken, marker);

    return text;
}

QString describeCommand(const QString &program, const QStringList &arguments)
{
    QStringList parts;
    parts.reserve(arguments.size() + 1);
    parts.append(QFileInfo(program).fileName());
    for (const QString &argument : arguments)
        parts.append(argument.contains(QLatin1Char(' ')) ? QLatin1Char('"') + argument + QLatin1Char('"')
                                                         : argument);
    return redact(parts.join(QLatin1Char(' ')));
}

} // namespace Log
} // namespace gitease::core
