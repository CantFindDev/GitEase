#pragma once

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QStringList>

namespace gitease::core {

struct GitCommand {
    QStringList arguments;              // without the leading "git"
    QString workingDirectory;
    QByteArray standardInput;
    QMap<QString, QString> extraEnvironment;
    bool readOnly = true;               // read-only commands skip optional locks
    bool reportProgress = false;        // parse --progress lines from stderr
    bool lowPriority = false;           // work GitEase does ahead of time: let everything else go first
};

struct GitResult {
    bool started = false;               // false if git could not be launched at all
    bool crashed = false;
    int exitCode = -1;
    QByteArray standardOutput;          // raw bytes; decode as UTF-8
    QString standardError;
    QString launchError;                // QProcess error text when !started

    bool succeeded() const { return started && !crashed && exitCode == 0; }
};

} // namespace gitease::core
