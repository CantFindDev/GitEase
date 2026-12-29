#pragma once

#include "core/preview/FmodProject.h"

#include <QWidget>

class QLabel;
class QScrollArea;
class QVBoxLayout;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

/// What changed in an FMOD Studio project, in Studio's own terms (docs/16): one card per event,
/// bus, bank... that was added, taken out or changed, with each setting that changed inside it
/// ("Audio 1 › gust.wav: Volume was -3 dB, now -6 dB"). Reads and compares the two sides away
/// from the interface's thread.
class FmodChangesView final : public QWidget {
    Q_OBJECT
public:
    explicit FmodChangesView(QWidget *parent = nullptr);

    /// Compares `files` and shows the result once it is ready; a newer call wins over an older one.
    /// With the project's folder on disk, banks the team keeps built in the project and that were not
    /// built again with these changes are named (`changedFiles`: every changed file, repository-relative).
    void showFiles(const core::FmodFiles &files, const QString &projectFolder = {}, const QStringList &changedFiles = {});
    /// Lets events be heard through the person's own FMOD Studio (docs/16): `backend` writes a copy of an
    /// older snapshot's project for Studio to open, `projectFolder` (repository-relative) is the FMOD
    /// project's folder. Without a backend, or without FMOD Studio on the computer, nothing is played.
    void setPlayback(core::IGitBackend *backend, const QString &projectFolder);
    /// Shows `changes` at once, with the banks `notBuilt` named above them.
    void showChanges(const core::FmodChanges &changes, const QStringList &notBuilt = {});

    /// The words for a part of a project: its name, or its kind ("Fader"), with what it changes
    /// ("Randomizer (Volume)").
    static QString partText(const core::FmodPart &part);
    /// The words for one detail of a changed thing, the parts it sits in first.
    static QString detailText(const core::FmodDetail &detail);

signals:
    /// A list is on screen: the comparison showFiles started is done.
    void shown();

private:
    /// A card for one changed thing.
    QWidget *thingCard(const core::FmodThingChange &thing);
    /// The row of Hear before / Hear now buttons and what they are doing, for a changed event.
    QWidget *playRow(const core::FmodThingChange &thing, QWidget *parent);
    /// Plays the event `eventId` from the project as the snapshot `revision` has it (empty: the project
    /// folder itself), saying how it went in `status`.
    void play(const QString &eventId, const QString &revision, QLabel *status);
    /// Where this project's copies of older FMOD projects are kept; empty without a backend.
    QString copiesFolder() const;
    /// Shows or hides the line saying Studio holds an older copy.
    void updateCopyNotice();

    core::IGitBackend *m_backend = nullptr;
    QString m_projectFolder;        ///< the FMOD project's folder, repository-relative
    QString m_ownFspro;             ///< the person's own .fspro, absolute
    core::FmodFiles m_files;        ///< the sides on screen, for their snapshots

    QScrollArea *m_scroll;
    QWidget *m_content;
    QVBoxLayout *m_list;
    QLabel *m_summary;
    QWidget *m_notBuilt;            ///< the warning about banks not built again
    QLabel *m_notBuiltText;
    QWidget *m_copyNotice;          ///< "FMOD Studio shows a copy from before" and Back to my project
    QLabel *m_noStudio;             ///< why nothing can be heard here
    int m_generation = 0;   ///< counts comparisons, so a late one never covers a newer one
};

} // namespace gitease::ui
