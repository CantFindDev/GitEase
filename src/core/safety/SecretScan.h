#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::core {

/// Something in a file that looks like a password or a key to an online service.
struct SecretFinding {
    QString path; ///< repo-relative, '/' separators
    QString kind; ///< "privateKey", "awsKey", "githubToken", ..., "keyFile", "envFile", "password", "apiKey"
    int line = 0; ///< 1-based; 0 when the file's name alone gave it away
    QString hint; ///< a key's first few characters and dots ("AKIA••••"); empty for a password

    bool operator==(const SecretFinding &) const = default;
};

/// Looking for passwords and keys in files before they go into a snapshot, where anyone who can
/// see the project (and every copy of it, forever) can read them. Pure apart from scanFiles().
class SecretScan {
public:
    /// Files bigger than this are not read: secrets live in small text files.
    static constexpr qint64 kReadUpTo = 1024 * 1024;
    /// Each file names at most this many findings.
    static constexpr int kPerFile = 5;

    /// What the file's name alone says it holds ("keyFile", "envFile"), or empty. A sample such as
    /// `.env.example` is not one.
    static QString kindOfName(const QString &path);

    /// The secrets in `content`, the contents of `path`. Binary contents find nothing.
    static QList<SecretFinding> inText(const QString &path, const QByteArray &content);

    /// Both checks over `paths` (repo-relative) under `root`, reading at most kReadUpTo bytes each.
    static QList<SecretFinding> scanFiles(const QString &root, const QStringList &paths);

    /// The distinct paths in `findings`, in order.
    static QStringList pathsOf(const QList<SecretFinding> &findings);
};

} // namespace gitease::core
