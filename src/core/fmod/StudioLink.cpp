#include "core/fmod/StudioLink.h"

#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QTimer>
#include <QVersionNumber>

#include <memory>

namespace gitease::core {
namespace {

constexpr quint16 kScriptingPort = 3663;
constexpr int kOpenTries = 300; // Studio may first ask whether to save the project it holds

/// The version in an install's name ("FMOD Studio 2.03.12"), or nothing.
QVersionNumber versionIn(const QString &path)
{
    static const QRegularExpression version(QStringLiteral("(\\d+(?:\\.\\d+)+)"));
    const QRegularExpressionMatch match = version.match(QFileInfo(path).fileName());
    return match.hasMatch() ? QVersionNumber::fromString(match.captured(1)) : QVersionNumber();
}

/// The same file, written the same way, for comparing what Studio holds with what GitEase asked for.
QString samePath(const QString &path)
{
    QString clean = QFileInfo(path).canonicalFilePath();
    if (clean.isEmpty())
        clean = QDir::cleanPath(path);
#ifdef Q_OS_WIN
    clean = clean.toLower();
#endif
    return clean;
}

} // namespace

StudioLink &StudioLink::instance()
{
    static StudioLink *link = new StudioLink;
    return *link;
}

QStringList StudioLink::newestFirst(QStringList candidates)
{
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const QString &a, const QString &b) { return versionIn(b) < versionIn(a); });
    return candidates;
}

QString StudioLink::findStudio()
{
    QStringList found;
#if defined(Q_OS_MACOS)
    for (const QString &folder : {QStringLiteral("/Applications"), QDir::homePath() + QStringLiteral("/Applications")}) {
        for (const QString &app : QDir(folder).entryList({QStringLiteral("FMOD Studio*.app")}, QDir::Dirs))
            found.append(QDir(folder).filePath(app));
    }
#elif defined(Q_OS_WIN)
    for (const QByteArray &variable : {QByteArray("ProgramFiles"), QByteArray("ProgramFiles(x86)")}) {
        const QString programs = qEnvironmentVariable(variable.constData());
        const QDir sound(programs + QStringLiteral("/FMOD SoundSystem"));
        for (const QString &install : sound.entryList({QStringLiteral("FMOD Studio*")}, QDir::Dirs)) {
            const QString exe = sound.filePath(install) + QStringLiteral("/fmodstudio.exe");
            if (QFileInfo::exists(exe))
                found.append(exe);
        }
    }
#endif
    found = newestFirst(found);
    return found.isEmpty() ? QString() : found.first();
}

StudioReply StudioLink::parseReply(const QByteArray &raw)
{
    const QString text = QString::fromUtf8(raw).trimmed();
    StudioReply reply;
    const qsizetype colon = text.indexOf(QStringLiteral("(): "));
    const QString kind = colon < 0 ? QString() : text.left(colon);
    reply.text = colon < 0 ? text : text.mid(colon + 4).trimmed();
    reply.ok = kind == QLatin1StringView("out") || kind == QLatin1StringView("log");
    return reply;
}

QString StudioLink::jsString(const QString &text)
{
    QString escaped;
    for (const QChar c : text) {
        if (c == QLatin1Char('\\') || c == QLatin1Char('"'))
            escaped += QLatin1Char('\\');
        if (c == QLatin1Char('\n'))
            escaped += QStringLiteral("\\n");
        else if (c.unicode() < 0x20)
            continue;
        else
            escaped += c;
    }
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

QString StudioLink::playScript(const QString &eventId)
{
    return QStringLiteral("(function(){var e=studio.project.lookup(%1);if(!e)return \"missing\";e.stopImmediate();e.play();return \"playing\";})()")
        .arg(jsString(eventId));
}

QString StudioLink::stopScript(const QString &eventId)
{
    return QStringLiteral("(function(){var e=studio.project.lookup(%1);if(e)e.stopImmediate();return \"stopped\";})()").arg(jsString(eventId));
}

void StudioLink::run(const QString &script, std::function<void(const StudioReply &)> done, int timeoutMs)
{
    auto *socket = new QTcpSocket(this);
    auto buffer = std::make_shared<QByteArray>();
    auto greeted = std::make_shared<bool>(false);
    auto finished = std::make_shared<bool>(false);
    auto *timer = new QTimer(socket);
    timer->setSingleShot(true);
    const auto finish = [socket, finished, done](const StudioReply &reply) {
        if (*finished)
            return;
        *finished = true;
        socket->disconnect();
        socket->abort();
        socket->deleteLater();
        if (done)
            done(reply);
    };
    connect(timer, &QTimer::timeout, socket, [finish] { finish({}); });
    connect(socket, &QTcpSocket::errorOccurred, socket, [finish] { finish({}); });
    connect(socket, &QTcpSocket::readyRead, socket, [socket, buffer, greeted, script, finish] {
        buffer->append(socket->readAll());
        qsizetype end;
        while ((end = buffer->indexOf('\0')) >= 0) {
            const QByteArray message = buffer->left(end);
            buffer->remove(0, end + 1);
            if (!*greeted) {
                // Studio says hello first; the script goes once it has.
                *greeted = true;
                socket->write(script.toUtf8() + '\n');
                continue;
            }
            if (message.trimmed().startsWith("log():"))
                continue; // Studio's own notes, not the answer
            finish(parseReply(message));
            return;
        }
    });
    timer->start(timeoutMs);
    socket->connectToHost(QStringLiteral("127.0.0.1"), kScriptingPort);
}

void StudioLink::openProject(const QString &fspro, std::function<void(bool)> done)
{
    QPointer<StudioLink> self(this);
    run(QStringLiteral("studio.project.filePath"), [self, fspro, done](const StudioReply &reply) {
        if (!self)
            return;
        if (reply.ok && samePath(reply.text) == samePath(fspro)) {
            done(true);
            return;
        }
        const QString studio = findStudio();
        if (studio.isEmpty()) {
            done(false);
            return;
        }
#if defined(Q_OS_MACOS)
        const bool started = QProcess::startDetached(QStringLiteral("/usr/bin/open"), {QStringLiteral("-a"), studio, fspro});
#else
        const bool started = QProcess::startDetached(studio, {fspro});
#endif
        if (!started) {
            done(false);
            return;
        }
        self->waitForProject(fspro, kOpenTries, done);
    });
}

void StudioLink::waitForProject(const QString &fspro, int triesLeft, std::function<void(bool)> done)
{
    QPointer<StudioLink> self(this);
    QTimer::singleShot(1000, this, [self, fspro, triesLeft, done] {
        if (!self)
            return;
        self->run(QStringLiteral("studio.project.filePath"), [self, fspro, triesLeft, done](const StudioReply &reply) {
            if (!self)
                return;
            if (reply.ok && samePath(reply.text) == samePath(fspro))
                done(true);
            else if (triesLeft <= 1)
                done(false);
            else
                self->waitForProject(fspro, triesLeft - 1, done);
        });
    });
}

void StudioLink::play(const QString &fspro, const QString &eventId, std::function<void(const StudioReply &)> done)
{
    QPointer<StudioLink> self(this);
    openProject(fspro, [self, eventId, done](bool open) {
        if (!self)
            return;
        if (!open) {
            done({});
            return;
        }
        self->run(playScript(eventId), [done](const StudioReply &reply) {
            StudioReply played = reply;
            played.ok = reply.ok && reply.text == QLatin1StringView("playing");
            done(played);
        });
    });
}

void StudioLink::forgetCopies(const QString &copiesFolder)
{
    if (copiesFolder.isEmpty() || !QFileInfo::exists(copiesFolder))
        return;
    run(QStringLiteral("studio.project.filePath"), [copiesFolder](const StudioReply &reply) {
        const QString shown = reply.ok ? samePath(reply.text) : QString();
        const QString folder = samePath(copiesFolder);
        const QDir copies(copiesFolder);
        for (const QString &name : copies.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString copy = samePath(copies.filePath(name));
            if (!shown.isEmpty() && shown.startsWith(copy + QLatin1Char('/')))
                continue; // Studio has this one open
            QDir(copies.filePath(name)).removeRecursively();
        }
        if (QDir(folder).isEmpty())
            QDir().rmdir(folder);
    });
}

void StudioLink::setSwitchedAwayFrom(const QString &own)
{
    if (own == m_switchedAwayFrom)
        return;
    m_switchedAwayFrom = own;
    emit switchedChanged();
}

} // namespace gitease::core
