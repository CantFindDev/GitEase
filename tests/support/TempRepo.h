#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

namespace gitease::test {

// A throwaway git repository for integration tests. Runs git synchronously (fine in tests).
class TempRepo {
public:
    // `folderName` lets tests put spaces and non-ASCII characters in the repository path.
    explicit TempRepo(const QString &folderName = QStringLiteral("repo"));

    static QString gitPath();

    bool isValid() const { return m_valid; }
    QString root() const { return m_root; }
    QString path(const QString &relative) const;

    // Runs git in the repo; returns stdout. Fails the current test (QTest) on a non-zero exit.
    QByteArray git(const QStringList &arguments) const;

    void writeFile(const QString &relative, const QByteArray &content) const;
    QByteArray readFile(const QString &relative) const; // empty if missing
    bool exists(const QString &relative) const;
    void commitAll(const QString &message) const;

private:
    QTemporaryDir m_tempDir;
    QString m_root;
    bool m_valid = false;
};

} // namespace gitease::test
