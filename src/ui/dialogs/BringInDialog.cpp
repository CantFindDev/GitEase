#include "ui/dialogs/BringInDialog.h"
#include "core/i18n/Localization.h"

#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "ui/OperationFeedback.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>

namespace gitease::ui {

BringInDialog::BringInDialog(core::IGitBackend &backend, const QString &source, const QString &currentVersion,
                             QWidget *parent, const QString &shownName)
    : QDialog(parent)
    , m_summary(new QLabel(core::L(QStringLiteral("bringIn.lookingWhatComeMore")), this))
    , m_snapshots(new QListWidget(this))
    , m_buttons(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this))
{
    const QString version = shownName.isEmpty() ? source : shownName;
    setWindowTitle(core::L(QStringLiteral("bringIn.bringVersion"), {{QStringLiteral("version"), version}}));
    auto *intro = new QLabel(core::L(QStringLiteral("bringIn.bringChangesVersionIntoVersionUnsaved"), {{QStringLiteral("version"), version}, {QStringLiteral("version2"), currentVersion}}),
                             this);
    intro->setWordWrap(true);
    m_summary->setWordWrap(true);
    m_buttons->button(QDialogButtonBox::Ok)->setText(core::L(QStringLiteral("bringIn.bring")));
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(false);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(intro);
    layout->addWidget(m_summary);
    layout->addWidget(m_snapshots, 1);
    layout->addWidget(m_buttons);
    resize(520, 420);

    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    QPointer<BringInDialog> self(this);
    whenSucceeded(this, backend.previewBringIn(source, [self, version](const core::BringInPreview &preview) {
        if (!self)
            return;
        if (preview.alreadyIncluded) {
            self->m_summary->setText(core::L(QStringLiteral("bringIn.everythingVersionAlreadyVersion"), {{QStringLiteral("version"), version}}));
            self->m_snapshots->hide();
            return;
        }
        const QString snapshots = preview.snapshots.size() == 1 ? core::L(QStringLiteral("bringIn.snapshot")) : core::L(QStringLiteral("bringIn.countSnapshots"), {{QStringLiteral("count"), preview.snapshots.size()}});
        const QString files = preview.files.size() == 1 ? core::L(QStringLiteral("bringIn.file")) : core::L(QStringLiteral("bringIn.countFiles"), {{QStringLiteral("count"), preview.files.size()}});
        QString summary = core::L(QStringLiteral("bringIn.snapshotChangingFilesCome"), {{QStringLiteral("snapshot"), snapshots}, {QStringLiteral("files"), files}});
        summary += QLatin1Char(' ');
        summary += preview.fastForward                         ? core::L(QStringLiteral("bringIn.versionSimplyMovesAheadNoExtra"))
                 : preview.way == core::BringInWay::PutOnTop ? core::L(QStringLiteral("bringIn.yourSnapshotsGoAfterNoExtra"))
                                                             : core::L(QStringLiteral("bringIn.giteaseSavesOneBroughtSnapshotBoth"));
        self->m_summary->setText(summary);
        const QDateTime now = QDateTime::currentDateTime();
        for (const core::Snapshot &snapshot : preview.snapshots) {
            self->m_snapshots->addItem(QStringLiteral("%1\n%2 · %3").arg(snapshot.subject, snapshot.authorName,
                                                                         TimelineDelegate::friendlyTime(snapshot.when, now)));
        }
        self->m_buttons->button(QDialogButtonBox::Ok)->setEnabled(true);
    }), [] {});
}

} // namespace gitease::ui
