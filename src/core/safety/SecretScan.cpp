#include "core/safety/SecretScan.h"

#include "core/fs/PathUtils.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

namespace gitease::core {
namespace {

/// A shape a known service gives its keys, and the part of the match that is the key itself.
struct KnownShape {
    const char *kind;
    QRegularExpression pattern;
};

/// The shapes of keys services hand out, most specific first: a line names only the first one found.
const QList<KnownShape> &knownShapes()
{
    static const QList<KnownShape> shapes{
        {"privateKey", QRegularExpression(QStringLiteral("-----BEGIN (?:[A-Z0-9]+ )*PRIVATE KEY(?: BLOCK)?-----"))},
        {"awsKey", QRegularExpression(QStringLiteral("\\b(?:AKIA|ASIA)[0-9A-Z]{16}\\b"))},
        {"githubToken", QRegularExpression(QStringLiteral("\\b(?:gh[pousr]_[A-Za-z0-9]{36,}|github_pat_[A-Za-z0-9_]{60,})"))},
        {"gitlabToken", QRegularExpression(QStringLiteral("\\bglpat-[A-Za-z0-9_\\-]{20,}"))},
        {"slackToken", QRegularExpression(QStringLiteral("\\bxox[abprs]-[A-Za-z0-9-]{10,}"))},
        {"stripeKey", QRegularExpression(QStringLiteral("\\b(?:sk|rk)_live_[A-Za-z0-9]{20,}"))},
        {"googleKey", QRegularExpression(QStringLiteral("\\bAIza[0-9A-Za-z_\\-]{35}"))},
        {"aiKey", QRegularExpression(QStringLiteral("\\bsk-(?:ant-|proj-)?(?=[A-Za-z0-9_\\-]*[0-9])[A-Za-z0-9_\\-]{20,}"))},
        {"sendgridKey", QRegularExpression(QStringLiteral("\\bSG\\.[A-Za-z0-9_\\-]{22}\\.[A-Za-z0-9_\\-]{43}"))},
        {"discordToken", QRegularExpression(QStringLiteral("\\b[MN][A-Za-z0-9]{23,25}\\.[A-Za-z0-9_\\-]{6}\\.[A-Za-z0-9_\\-]{27,}"))},
    };
    return shapes;
}

/// A web address with a password in it: postgres://ada:hunter22@db.example.org
const QRegularExpression &passwordInAddress()
{
    static const QRegularExpression pattern(QStringLiteral("\\b[a-zA-Z][a-zA-Z0-9+.\\-]*://[^\\s:/@\"']+:([^\\s@/\"']{3,})@"));
    return pattern;
}

/// A quoted value given to a name that says it is secret: api_key = "…", "password": "…"
const QRegularExpression &quotedSecret()
{
    static const QRegularExpression pattern(QStringLiteral(
        "(?:^|[^A-Za-z0-9])((?:api|access|auth|client|secret|private)[_\\-]?(?:key|token|secret)|apikey|secret|password|passwd|pwd|token)"
        "[\"']?\\s*(?::=|=>|:|=)\\s*[\"']([^\"'\\s]{8,})[\"']"),
        QRegularExpression::CaseInsensitiveOption);
    return pattern;
}

/// An unquoted value given to a shouting name that says it is secret, as `.env` files and shells
/// write them: export STRIPE_SECRET_KEY=abc123…
const QRegularExpression &bareSecret()
{
    static const QRegularExpression pattern(QStringLiteral(
        "^\\s*(?:export\\s+)?([A-Z0-9_]*(?:KEY|TOKEN|SECRET|PASSWORD|PASSWD)[A-Z0-9_]*)\\s*=\\s*([^\\s\"'#]{8,})\\s*$"));
    return pattern;
}

/// True for a value that only stands in for a secret: "your-key-here", "${API_KEY}", "xxxxxxxx".
bool isPlaceholder(const QString &value)
{
    const QString lower = value.toLower();
    static const QStringList standIns{
        QStringLiteral("your"), QStringLiteral("xxx"), QStringLiteral("example"), QStringLiteral("placeholder"),
        QStringLiteral("changeme"), QStringLiteral("change_me"), QStringLiteral("change-me"), QStringLiteral("dummy"),
        QStringLiteral("sample"), QStringLiteral("redacted"), QStringLiteral("replace"), QStringLiteral("insert"),
        QStringLiteral("<"), QStringLiteral(">"), QStringLiteral("${"), QStringLiteral("{{"), QStringLiteral("%("),
        QStringLiteral("process.env"), QStringLiteral("env("), QStringLiteral("getenv"), QStringLiteral("environ"),
        QStringLiteral("***"), QStringLiteral("..."), QStringLiteral("••")};
    for (const QString &standIn : standIns) {
        if (lower.contains(standIn))
            return true;
    }
    if (lower.startsWith(QLatin1Char('$')) || lower.startsWith(QLatin1Char('%')))
        return true;
    // The word itself, as examples write it: https://someone:secret@host
    static const QStringList words{QStringLiteral("secret"), QStringLiteral("password"), QStringLiteral("passwd"),
                                   QStringLiteral("pass"), QStringLiteral("pwd"), QStringLiteral("token"),
                                   QStringLiteral("apikey"), QStringLiteral("api_key")};
    if (words.contains(lower))
        return true;
    // One character over and over ("aaaaaaaa", "00000000").
    return value.count(value.front()) == value.size();
}

/// True when `value` mixes letters and digits, as made-up keys do and ordinary words don't.
bool looksMadeUp(const QString &value)
{
    bool letter = false;
    bool digit = false;
    for (const QChar c : value) {
        letter = letter || c.isLetter();
        digit = digit || c.isDigit();
    }
    return letter && digit;
}

/// "AKIA••••": enough to find it in the file, never enough to use it.
QString hintFor(const QString &secret)
{
    return secret.left(4) + QStringLiteral("••••");
}

/// The first secret on `line`, or a finding with an empty kind.
SecretFinding inLine(const QString &line)
{
    for (const KnownShape &shape : knownShapes()) {
        const QRegularExpressionMatch match = shape.pattern.match(line);
        if (match.hasMatch() && !isPlaceholder(match.captured(0)))
            return {QString(), QString::fromLatin1(shape.kind), 0, hintFor(match.captured(0))};
    }
    const QRegularExpressionMatch address = passwordInAddress().match(line);
    if (address.hasMatch() && !isPlaceholder(address.captured(1)))
        return {QString(), QStringLiteral("password"), 0, QString()};

    for (const QRegularExpression *pattern : {&quotedSecret(), &bareSecret()}) {
        const QRegularExpressionMatch match = pattern->match(line);
        if (!match.hasMatch())
            continue;
        const QString name = match.captured(1).toLower();
        const QString value = match.captured(2);
        if (isPlaceholder(value))
            continue;
        const bool password = name.contains(QLatin1StringView("pass")) || name == QLatin1StringView("pwd");
        // A key is made up of letters and digits; a password can be anything that isn't a stand-in.
        if (!password && !looksMadeUp(value))
            continue;
        // A password's first letters are a real clue to it; a key's are often only its service's mark.
        if (password)
            return {QString(), QStringLiteral("password"), 0, QString()};
        return {QString(), QStringLiteral("apiKey"), 0, hintFor(value)};
    }
    return {};
}

} // namespace

QString SecretScan::kindOfName(const QString &path)
{
    const QString name = QFileInfo(path).fileName().toLower();
    static const QStringList samples{QStringLiteral("example"), QStringLiteral("sample"), QStringLiteral("template"),
                                     QStringLiteral("dist"), QStringLiteral("defaults")};
    if (name == QLatin1StringView(".env") || name.endsWith(QLatin1StringView(".env"))
        || name.startsWith(QLatin1StringView(".env."))) {
        for (const QString &sample : samples) {
            if (name.contains(sample))
                return {};
        }
        return QStringLiteral("envFile");
    }

    static const QStringList keyNames{QStringLiteral("id_rsa"), QStringLiteral("id_dsa"), QStringLiteral("id_ecdsa"),
                                      QStringLiteral("id_ed25519")};
    static const QStringList keySuffixes{QStringLiteral("key"), QStringLiteral("p12"), QStringLiteral("pfx"),
                                         QStringLiteral("keystore"), QStringLiteral("jks"), QStringLiteral("ppk")};
    if (keyNames.contains(name) || keySuffixes.contains(QFileInfo(name).suffix()))
        return QStringLiteral("keyFile");

    static const QStringList passwordNames{QStringLiteral(".netrc"), QStringLiteral("_netrc"), QStringLiteral(".git-credentials"),
                                           QStringLiteral(".htpasswd"), QStringLiteral(".pgpass")};
    if (passwordNames.contains(name))
        return QStringLiteral("passwordFile");
    return {};
}

QList<SecretFinding> SecretScan::inText(const QString &path, const QByteArray &content)
{
    // Pictures, sounds and other binary files: what looks like a key there is chance.
    if (content.left(8000).contains('\0'))
        return {};

    QList<SecretFinding> findings;
    const QStringList lines = QString::fromUtf8(content).split(QLatin1Char('\n'));
    for (qsizetype i = 0; i < lines.size() && findings.size() < kPerFile; ++i) {
        SecretFinding found = inLine(lines[i]);
        if (found.kind.isEmpty())
            continue;
        found.path = path;
        found.line = int(i + 1);
        findings.append(found);
    }
    return findings;
}

QList<SecretFinding> SecretScan::scanFiles(const QString &root, const QStringList &paths)
{
    QList<SecretFinding> findings;
    for (const QString &path : paths) {
        const QString byName = kindOfName(path);
        if (!byName.isEmpty()) {
            findings.append({path, byName, 0, QString()});
            continue;
        }
        QFile file(PathUtils::absolutePath(root, path));
        if (file.size() > kReadUpTo || !file.open(QIODevice::ReadOnly))
            continue;
        findings.append(inText(path, file.read(kReadUpTo)));
    }
    return findings;
}

QStringList SecretScan::pathsOf(const QList<SecretFinding> &findings)
{
    QStringList paths;
    for (const SecretFinding &finding : findings) {
        if (!paths.contains(finding.path))
            paths.append(finding.path);
    }
    return paths;
}

} // namespace gitease::core
