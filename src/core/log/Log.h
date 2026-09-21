#pragma once

#include <QLoggingCategory>
#include <QString>

namespace gitease::core {

// The areas a line can come from, so a noisy one can be quietened without losing the rest.
// Toggled at runtime, or from outside with QT_LOGGING_RULES, e.g.
//   QT_LOGGING_RULES="gitease.git.debug=false"
Q_DECLARE_LOGGING_CATEGORY(logGit)
Q_DECLARE_LOGGING_CATEGORY(logUi)
Q_DECLARE_LOGGING_CATEGORY(logBackup)
Q_DECLARE_LOGGING_CATEGORY(logNotes)
Q_DECLARE_LOGGING_CATEGORY(logLfs)
Q_DECLARE_LOGGING_CATEGORY(logNet)
Q_DECLARE_LOGGING_CATEGORY(logAgent)

// Writing what GitEase did to a file, so a problem can be looked into after it happened rather
// than reproduced (docs/10). Every git command it runs goes through here.
namespace Log {

// Starts writing to <folder>/gitease.log, keeping the previous `keepRuns` files beside it.
// An empty `folder` means the usual place: AppDataLocation/logs. Returns false when the folder
// can't be written, and GitEase then runs without a log rather than refusing to start.
bool start(const QString &folder = {}, int keepRuns = 5);
void stop();

// Where the log is being written, or empty when it isn't.
QString currentFile();
QString folder();

// Everything at or above this level is written. Debug builds start at Debug, release at Info.
void setLevel(QtMsgType level);
QtMsgType level();

// Turns a level written by a person ("debug", "info", "warning", "error") into a QtMsgType.
// Returns false for anything else, leaving `level` alone.
bool levelFromName(const QString &name, QtMsgType *level);

// Replaces anything that looks like a password or a token with a marker. Everything written to
// the log goes through this: a log is a file people paste into chat windows and bug reports.
QString redact(QString text);

// A command line as one readable, redacted string, for the "running" line.
QString describeCommand(const QString &program, const QStringList &arguments);

// Keeps the file from growing without bound within one long run.
inline constexpr qint64 kMaxBytes = 8 * 1024 * 1024;

// How much of a command's output is worth keeping: enough to see what went wrong, not so much
// that one bad command fills the file.
inline constexpr int kMaxOutputChars = 2000;

} // namespace Log
} // namespace gitease::core
