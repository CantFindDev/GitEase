#include "ui/dialogs/BringInDialog.h"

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

BringInDialog::BringInDialog(core::IGitBackend &backend, const QString &version, const QString &currentVersion,
                             QWidget *parent)
    : QDialog(parent)
    , m_summary(new QLabel(tr("Looking at what would come in…"), this))
    , m_snapshots(new QListWidget(this))
    , m_buttons(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this))
{
    setWindowTitle(tr("Bring in \"%1\"").arg(version));
    auto *intro = new QLabel(tr("Bring the changes from \"%1\" into \"%2\"? Your unsaved work is kept safe while this happens.")
                                 .arg(version, currentVersion),
                             this);
    intro->setWordWrap(true);
    m_summary->setWordWrap(true);
    m_buttons->button(QDialogButtonBox::Ok)->setText(tr("Bring in"));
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
    whenSucceeded(this, backend.previewBringIn(version, [self, version](const core::BringInPreview &preview) {
        if (!self)
            return;
        if (preview.alreadyIncluded) {
            self->m_summary->setText(tr("Everything from \"%1\" is already in your version.").arg(version));
            self->m_snapshots->hide();
            return;
        }
        const QString snapshots = preview.snapshots.size() == 1 ? tr("1 snapshot") : tr("%1 snapshots").arg(preview.snapshots.size());
        const QString files = preview.files.size() == 1 ? tr("1 file") : tr("%1 files").arg(preview.files.size());
        QString summary = tr("%1 changing %2 will come in.").arg(snapshots, files);
        summary += QLatin1Char(' ');
        summary += preview.fastForward ? tr("Your version simply moves ahead; no extra snapshot is needed.")
                                       : tr("GitEase saves one \"Brought in\" snapshot. If both versions changed the same "
                                            "file, you'll choose what to keep.");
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
