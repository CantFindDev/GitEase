#include "ui/dialogs/BigFileOfferDialog.h"

#include "core/fs/PathUtils.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "ui/OperationFeedback.h"
#include "ui/dialogs/ErrorDialog.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

// At most this many files are named one by one; the rest are counted.
constexpr int kNamedFiles = 6;

QString sizeText(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

QString fileLines(const QList<core::OversizeFile> &files)
{
    QStringList lines;
    for (const core::OversizeFile &file : files) {
        if (lines.size() == kNamedFiles) {
            lines.append(BigFileOfferDialog::tr("…and %n more", nullptr,
                                                int(files.size() - kNamedFiles)));
            break;
        }
        const QString name = core::PathUtils::displayPath(file.path);
        lines.append(file.bytes > 0 ? QStringLiteral("• %1  (%2)").arg(name, sizeText(file.bytes))
                                    : QStringLiteral("• %1").arg(name));
    }
    return lines.join(QLatin1Char('\n'));
}

} // namespace

BigFileOfferDialog::BigFileOfferDialog(core::IGitBackend &backend, Moment moment, core::BigFileFix fix,
                                       QWidget *parent)
    : QDialog(parent)
    , m_backend(backend)
    , m_moment(moment)
    , m_fix(std::move(fix))
    , m_problem(new QLabel(this))
    , m_store(new QPushButton(this))
    , m_notNow(new QPushButton(this))
{
    const bool refused = m_moment == Moment::AfterRefused;
    const int count = int(m_fix.files.size());
    setWindowTitle(refused ? tr("Too big to upload") : tr("That's a big file"));

    auto *heading = new QLabel(this);
    QFont headingFont = heading->font();
    headingFont.setBold(true);
    headingFont.setPointSizeF(headingFont.pointSizeF() * 1.2);
    heading->setFont(headingFont);
    heading->setWordWrap(true);
    const bool one = count == 1;
    if (refused)
        heading->setText(one ? tr("GitHub won't take this file the normal way")
                             : tr("GitHub won't take these files the normal way"));
    else
        heading->setText(one ? tr("This file is large") : tr("These files are large"));

    auto *explanation = new QLabel(this);
    explanation->setWordWrap(true);
    explanation->setText(refused
        ? tr("A single file can't be bigger than 100 MB inside a snapshot. Nothing is lost — "
             "everything is still in your folder and in your snapshots here.")
        : tr("Big files make a project slow and heavy, because every snapshot would keep another whole "
             "copy. GitEase can store files like this alongside the project instead."));

    auto *list = new QLabel(fileLines(m_fix.files), this);
    list->setTextInteractionFlags(Qt::TextSelectableByMouse);
    list->setWordWrap(true);
    list->setContentsMargins(8, 4, 0, 4);

    auto *plan = new QLabel(this);
    plan->setWordWrap(true);
    QStringList planLines;
    const QString kinds = m_fix.kinds.join(tr(", "));
    planLines.append(m_fix.onlySnapshots()
        ? tr("This kind of file is already stored alongside the project, but the copies inside your "
             "snapshots were saved before that was set up.")
        : tr("GitEase will store these kinds of file alongside the project from now on: %1.").arg(kinds));
    if (refused) {
        planLines.append(tr("It will move those copies out of the snapshots you haven't uploaded yet, then upload "
                            "again. Snapshots that are already online are never touched, and everything as it is "
                            "now is kept in \"Put aside\" first, so you can always get it back."));
    } else {
        planLines.append(tr("Your files don't change — you keep working exactly as before. This counts from this "
                            "snapshot on."));
    }
    plan->setText(planLines.join(QLatin1Char('\n')));

    m_problem->setWordWrap(true);
    m_problem->setStyleSheet(QStringLiteral("color: #e0703a;"));
    m_problem->hide();

    m_store->setText(refused ? tr("Store this kind of file alongside the project and try again")
                             : tr("Store files like this alongside the project"));
    m_store->setDefault(true);
    connect(m_store, &QPushButton::clicked, this, &BigFileOfferDialog::apply);

    m_notNow->setText(refused ? tr("Not now")
                              : (one ? tr("Save it the normal way") : tr("Save them the normal way")));
    connect(m_notNow, &QPushButton::clicked, this, &QDialog::reject);

    m_store->setMinimumHeight(m_store->sizeHint().height() * 4 / 3);
    m_notNow->setMinimumHeight(m_store->minimumHeight());

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(12);
    buttons->addStretch();
    buttons->addWidget(m_notNow);
    buttons->addWidget(m_store);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(12);
    layout->addWidget(heading);
    layout->addWidget(explanation);
    layout->addWidget(list);
    layout->addWidget(plan);
    layout->addWidget(m_problem);
    layout->addStretch();
    layout->addSpacing(8);
    layout->addLayout(buttons);
    setMinimumWidth(600);
}

bool BigFileOfferDialog::offer(core::IGitBackend &backend, Moment moment, const core::BigFileFix &fix,
                               QWidget *parent)
{
    if (fix.isEmpty())
        return false;
    BigFileOfferDialog dialog(backend, moment, fix, parent);
    return dialog.exec() == QDialog::Accepted;
}

void BigFileOfferDialog::apply()
{
    setBusy(true);
    m_problem->hide();
    // Before the snapshot exists the setting is enough; afterwards the snapshots have to be converted.
    core::GitOperation *operation = m_moment == Moment::AfterRefused
        ? m_backend.storeBigFilesSeparately(m_fix.add, m_fix.convert)
        : m_backend.setLargeFileTypes(m_fix.add);
    onFinished(this, operation, [this] { accept(); }, [this](const core::UserFacingError &error) {
        setBusy(false);
        if (error.isError())
            ErrorDialog::showError(error, this);
    });
}

void BigFileOfferDialog::setBusy(bool busy)
{
    m_store->setEnabled(!busy);
    m_notNow->setEnabled(!busy);
    m_store->setText(busy ? tr("Working…")
                          : (m_moment == Moment::AfterRefused
                                 ? tr("Store this kind of file alongside the project and try again")
                                 : tr("Store files like this alongside the project")));
}

} // namespace gitease::ui
