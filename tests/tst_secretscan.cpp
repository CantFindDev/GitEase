#include "core/safety/SecretScan.h"

#include "support/TempRepo.h"

#include <QTest>

using namespace gitease::core;
using gitease::test::TempRepo;

namespace {

/// `head` and `tail` joined, so this file never holds a whole key that an online service's own
/// secret check would refuse to take.
QByteArray joined(const char *head, const char *tail)
{
    return QByteArray(head) + QByteArray(tail);
}

/// The kinds found in `content`, in order.
QStringList kinds(const QByteArray &content)
{
    QStringList result;
    for (const SecretFinding &finding : SecretScan::inText(QStringLiteral("file.txt"), content))
        result.append(finding.kind);
    return result;
}

} // namespace

class TestSecretScan : public QObject {
    Q_OBJECT

private slots:
    /// Keys in the shapes services hand them out are named by their service.
    void findsKnownShapes_data()
    {
        QTest::addColumn<QByteArray>("content");
        QTest::addColumn<QString>("kind");
        QTest::newRow("aws") << joined("aws = AKIA", "Q7W2E5R8T1Y4U6I9") << "awsKey";
        QTest::newRow("github") << joined("token: ghp_", "a1B2c3D4e5F6g7H8i9J0k1L2m3N4o5P6q7R8") << "githubToken";
        QTest::newRow("gitlab") << joined("glpat-", "x7Yq2Lm9Nb4Vc1Zt8Rw3") << "gitlabToken";
        QTest::newRow("stripe") << joined("sk_live_", "4eC39HqLyjWDarjtT1zdp7dc") << "stripeKey";
        QTest::newRow("google") << joined("AIza", "SyD3fG7hJ9kL1mN5pQ8rS2tU6vW0xY4zA7b") << "googleKey";
        QTest::newRow("ai") << joined("OPENAI = \"sk-proj-", "Ab12Cd34Ef56Gh78Ij90Kl\"") << "aiKey";
        QTest::newRow("private key") << joined("-----BEGIN RSA PRIVATE", " KEY-----") << "privateKey";
        QTest::newRow("in an address") << joined("db = postgres://ada:hunter", "22@db.local/app") << "password";
    }

    void findsKnownShapes()
    {
        QFETCH(QByteArray, content);
        QFETCH(QString, kind);
        QCOMPARE(kinds(content), QStringList{kind});
    }

    /// A value given to a name that says it is secret counts, quoted or as `.env` writes it.
    void findsNamedSecrets()
    {
        QCOMPARE(kinds("\"api_key\": \"9f8e7d6c5b4a3210\""), QStringList{QStringLiteral("apiKey")});
        QCOMPARE(kinds("password = 'correct horse'"), QStringList{}); // has a space: wording, not a password
        QCOMPARE(kinds("password = 'Tr0ub4dor&3'"), QStringList{QStringLiteral("password")});
        QCOMPARE(kinds("export MAILER_SECRET_KEY=q8w7e6r5t4y3"), QStringList{QStringLiteral("apiKey")});
    }

    /// Stand-ins, variables, words and binary files are not secrets.
    void ignoresStandIns()
    {
        QCOMPARE(kinds("api_key = \"your-api-key-here\""), QStringList{});
        QCOMPARE(kinds("API_TOKEN=${API_TOKEN}"), QStringList{});
        QCOMPARE(kinds(joined("AKIA", "XXXXXXXXXXXXXXXX")), QStringList{});
        QCOMPARE(kinds("token = \"abcdefghijkl\""), QStringList{}); // a key mixes letters and digits
        QCOMPARE(kinds("\"passwordHint\": \"Type the password\""), QStringList{});
        QCOMPARE(kinds("https://someone:secret@host/project.git"), QStringList{});
        QCOMPARE(kinds(QByteArray("\x89PNG\0\0", 6) + joined("AKIA", "Q7W2E5R8T1Y4U6I9")), QStringList{});
    }

    /// The finding names its line and only the start of the secret.
    void namesLineAndHidesSecret()
    {
        const QList<SecretFinding> found = SecretScan::inText(QStringLiteral("a.txt"), joined("one\ntwo\nkey=AKIA", "Q7W2E5R8T1Y4U6I9\n"));
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().line, 3);
        QCOMPARE(found.first().hint, QStringLiteral("AKIA••••"));
    }

    /// Some files hold secrets by their nature; their samples don't.
    void kindOfName()
    {
        QCOMPARE(SecretScan::kindOfName(QStringLiteral(".env")), QStringLiteral("envFile"));
        QCOMPARE(SecretScan::kindOfName(QStringLiteral("server/.env.local")), QStringLiteral("envFile"));
        QCOMPARE(SecretScan::kindOfName(QStringLiteral(".env.example")), QString());
        QCOMPARE(SecretScan::kindOfName(QStringLiteral("Android/user.keystore")), QStringLiteral("keyFile"));
        QCOMPARE(SecretScan::kindOfName(QStringLiteral("id_ed25519")), QStringLiteral("keyFile"));
        QCOMPARE(SecretScan::kindOfName(QStringLiteral("id_ed25519.pub")), QString());
        QCOMPARE(SecretScan::kindOfName(QStringLiteral(".git-credentials")), QStringLiteral("passwordFile"));
        QCOMPARE(SecretScan::kindOfName(QStringLiteral("art/cover.psd")), QString());
    }

    /// Files are read from the project folder; names alone are enough for key files.
    void scansFiles()
    {
        TempRepo repo;
        repo.writeFile(QStringLiteral("config/settings.json"), joined("{\"key\": \"AKIA", "Q7W2E5R8T1Y4U6I9\"}"));
        repo.writeFile(QStringLiteral(".env"), "NAME=value");
        repo.writeFile(QStringLiteral("notes.txt"), "nothing here");
        const QList<SecretFinding> found = SecretScan::scanFiles(repo.root(),
            {QStringLiteral("config/settings.json"), QStringLiteral(".env"), QStringLiteral("notes.txt"), QStringLiteral("gone.txt")});
        QCOMPARE(SecretScan::pathsOf(found), (QStringList{QStringLiteral("config/settings.json"), QStringLiteral(".env")}));
        QCOMPARE(found.at(1).line, 0);
    }
};

QTEST_GUILESS_MAIN(TestSecretScan)
#include "tst_secretscan.moc"
