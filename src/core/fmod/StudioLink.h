#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

namespace gitease::core {

/// What FMOD Studio said back to one script over its scripting connection.
struct StudioReply {
    bool ok = false;            ///< the script ran; false for an error or no answer
    QString text;               ///< what the script returned, or the error
};

/// Talking to the person's own FMOD Studio (docs/16): GitEase never carries any FMOD code, so it plays
/// events by asking the Studio installed on the computer, through the scripting connection Studio offers
/// on 127.0.0.1:3663 (UTF-8 JavaScript in, "out(): ..." or "error(): ..." back, each message ending in a
/// zero byte). Only fixed scripts with GUIDs and paths as values are sent, never words from a project.
class StudioLink final : public QObject {
    Q_OBJECT
public:
    /// The one link the program shares, so every screen knows which project GitEase switched Studio to.
    static StudioLink &instance();

    /// Where FMOD Studio is installed: the app on macOS, fmodstudio.exe on Windows; empty when it isn't
    /// (FMOD Studio has no Linux version). The newest when there are several.
    static QString findStudio();
    /// `candidates` (installed Studio folders or apps) ordered newest first by the version in their names.
    static QStringList newestFirst(QStringList candidates);
    /// One message Studio sent, `raw` without its zero byte.
    static StudioReply parseReply(const QByteArray &raw);
    /// A JavaScript string literal holding `text`.
    static QString jsString(const QString &text);
    /// The script that plays the event with `eventId` (a GUID) from its start, stopping it first.
    static QString playScript(const QString &eventId);
    /// The script that stops the event with `eventId` at once.
    static QString stopScript(const QString &eventId);

    /// Runs `script` in the running Studio and hands back its reply; a Studio that isn't running (or
    /// doesn't answer in `timeoutMs`) is a reply that isn't ok.
    void run(const QString &script, std::function<void(const StudioReply &)> done, int timeoutMs = 4000);
    /// Makes Studio hold the project `fspro` (starting Studio when it isn't running), then calls `done`
    /// with whether it does, within five minutes: Studio may first ask the person whether to save the
    /// project it holds.
    void openProject(const QString &fspro, std::function<void(bool)> done);
    /// Plays the event `eventId` in the project `fspro`, opening it first when Studio holds another.
    void play(const QString &fspro, const QString &eventId, std::function<void(const StudioReply &)> done);

    /// Removes the copies of older projects GitEase wrote under `copiesFolder` (`<git dir>/gitease/fmod`)
    /// once FMOD Studio shows none of them: asks Studio which project it holds first, and keeps the
    /// copy it shows (docs/16).
    void forgetCopies(const QString &copiesFolder);

    /// The person's own project GitEase switched Studio away from to play an older copy; empty when
    /// Studio holds what the person had open.
    QString switchedAwayFrom() const { return m_switchedAwayFrom; }
    /// Remembers that GitEase opened a copy in place of `own`; empty forgets it.
    void setSwitchedAwayFrom(const QString &own);

signals:
    /// GitEase switched Studio to a copy, or back.
    void switchedChanged();

private:
    using QObject::QObject;
    /// Asks Studio every second which project it holds until it is `fspro` or `triesLeft` runs out.
    void waitForProject(const QString &fspro, int triesLeft, std::function<void(bool)> done);

    QString m_switchedAwayFrom;
};

} // namespace gitease::core
