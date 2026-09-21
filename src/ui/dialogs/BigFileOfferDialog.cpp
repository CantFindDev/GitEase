#include "ui/dialogs/BigFileOfferDialog.h"
#include "core/i18n/Localization.h"
#include "ui/theme/Theme.h"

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
            lines.append(core::Ln(QStringLiteral("bigFileOffer.countMore"), int(files.size() - kNamedFiles)));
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
    setWindowTitle(refused ? core::L(QStringLiteral("bigFileOffer.tooBigUpload")) : core::L(QStringLiteral("bigFileOffer.thatsBigFile")));

    auto *heading = new QLabel(this);
    QFont headingFont = themeFont(QStringLiteral("title"));
    headingFont.setBold(true);
    heading->setFont(headingFont);
    heading->setWordWrap(true);
    const bool one = count == 1;
    if (refused)
        heading->setText(one ? core::L(QStringLiteral("bigFileOffer.githubWontTakeFileNormalWay"))
                             : core::L(QStringLiteral("bigFileOffer.githubWontTakeTheseFilesNormal")));
    else
        heading->setText(one ? core::L(QStringLiteral("bigFileOffer.fileLarge")) : core::L(QStringLiteral("bigFileOffer.theseFilesLarge")));

    auto *explanation = new QLabel(this);
    explanation->setWordWrap(true);
    explanation->setText(refused
        ? core::L(QStringLiteral("bigFileOffer.singleFileCantBiggerThanMb"))
        : core::L(QStringLiteral("bigFileOffer.bigFilesMakeProjectSlowHeavy")));

    auto *list = new QLabel(fileLines(m_fix.files), this);
    list->setTextInteractionFlags(Qt::TextSelectableByMouse);
    list->setWordWrap(true);
    list->setContentsMargins(themeSpace(QStringLiteral("sm")), themeSpace(QStringLiteral("xs")), 0,
                             themeSpace(QStringLiteral("xs")));

    auto *plan = new QLabel(this);
    plan->setWordWrap(true);
    QStringList planLines;
    const QString kinds = m_fix.kinds.join(core::L(QStringLiteral("bigFileOffer.text")));
    planLines.append(m_fix.onlySnapshots()
        ? core::L(QStringLiteral("bigFileOffer.kindFileAlreadyStoredAlongsideProject"))
        : core::L(QStringLiteral("bigFileOffer.giteaseStoreTheseKindsFileAlongside"), {{QStringLiteral("kinds"), kinds}}));
    if (refused) {
        planLines.append(core::L(QStringLiteral("bigFileOffer.moveThoseCopiesOutSnapshotsHavent")));
    } else {
        planLines.append(core::L(QStringLiteral("bigFileOffer.filesDontChangeKeepWorkingExactly")));
    }
    plan->setText(planLines.join(QLatin1Char('\n')));

    m_problem->setWordWrap(true);
    m_problem->setStyleSheet(QStringLiteral("color: %1;")
                                 .arg(themeColor(QStringLiteral("color.problem")).name()));
    m_problem->hide();

    m_store->setText(refused ? core::L(QStringLiteral("bigFileOffer.storeKindFileAlongsideProjectTry"))
                             : core::L(QStringLiteral("bigFileOffer.storeFilesLikeAlongsideProject")));
    m_store->setDefault(true);
    connect(m_store, &QPushButton::clicked, this, &BigFileOfferDialog::apply);

    m_notNow->setText(refused ? core::L(QStringLiteral("bigFileOffer.notNow"))
                              : (one ? core::L(QStringLiteral("bigFileOffer.saveNormalWay2")) : core::L(QStringLiteral("bigFileOffer.saveNormalWay"))));
    connect(m_notNow, &QPushButton::clicked, this, &QDialog::reject);

    m_store->setMinimumHeight(m_store->sizeHint().height() * 4 / 3);
    m_notNow->setMinimumHeight(m_store->minimumHeight());

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(themeSpace(QStringLiteral("md")));
    buttons->addStretch();
    buttons->addWidget(m_notNow);
    buttons->addWidget(m_store);

    auto *layout = new QVBoxLayout(this);
    const int pad = themeSpace(QStringLiteral("xl"));
    layout->setContentsMargins(pad, pad, pad, pad);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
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
    m_store->setText(busy ? core::L(QStringLiteral("bigFileOffer.workingMore"))
                          : (m_moment == Moment::AfterRefused
                                 ? core::L(QStringLiteral("bigFileOffer.storeKindFileAlongsideProjectTry"))
                                 : core::L(QStringLiteral("bigFileOffer.storeFilesLikeAlongsideProject"))));
}

} // namespace gitease::ui
