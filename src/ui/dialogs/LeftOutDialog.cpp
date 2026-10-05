#include "ui/dialogs/LeftOutDialog.h"

#include "core/i18n/Localization.h"
#include "core/lfs/IgnoreList.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/OperationFeedback.h"
#include "ui/theme/Theme.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

namespace gitease::ui {

LeftOutDialog::LeftOutDialog(core::IGitBackend &backend, QWidget *parent)
    : QDialog(parent)
    , m_backend(backend)
    , m_ours(new QListWidget(this))
    , m_theirs(new QListWidget(this))
    , m_remove(new QPushButton(core::L(QStringLiteral("leftOut.remove")), this))
{
    setWindowTitle(core::L(QStringLiteral("leftOut.windowTitle")));
    auto *intro = new QLabel(core::L(QStringLiteral("leftOut.intro")), this);
    intro->setWordWrap(true);
    auto *oursLabel = new QLabel(core::L(QStringLiteral("leftOut.byGitease")), this);
    auto *theirsLabel = new QLabel(core::L(QStringLiteral("leftOut.byOthers")), this);
    auto *theirsHint = new QLabel(core::L(QStringLiteral("leftOut.byOthersHint")), this);
    theirsHint->setWordWrap(true);
    theirsHint->setForegroundRole(QPalette::PlaceholderText);
    QFont mono = themeMonoFont(QStringLiteral("md"));
    for (QListWidget *list : {m_ours, m_theirs})
        list->setFont(mono);
    m_ours->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_theirs->setSelectionMode(QAbstractItemView::NoSelection);
    m_remove->setToolTip(core::L(QStringLiteral("leftOut.removeHint")));
    m_remove->setEnabled(false);
    connect(m_ours, &QListWidget::itemSelectionChanged, this, [this] { m_remove->setEnabled(!m_ours->selectedItems().isEmpty()); });
    connect(m_remove, &QPushButton::clicked, this, &LeftOutDialog::removeSelected);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addWidget(intro);
    layout->addWidget(oursLabel);
    layout->addWidget(m_ours, 1);
    layout->addWidget(m_remove, 0, Qt::AlignLeft);
    layout->addSpacing(themeSpace(QStringLiteral("md")));
    layout->addWidget(theirsLabel);
    layout->addWidget(theirsHint);
    layout->addWidget(m_theirs, 1);
    layout->addWidget(buttons);
    setMinimumWidth(480);
    reload();
}

void LeftOutDialog::reload()
{
    QFile file(QDir(m_backend.state()->root()).filePath(QStringLiteral(".gitignore")));
    const QByteArray text = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    const QStringList ours = core::IgnoreList::addedByGitEase(text);
    m_ours->clear();
    m_ours->addItems(ours);
    m_theirs->clear();
    for (const QByteArray &raw : text.split('\n')) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (!line.isEmpty() && !line.startsWith(QLatin1Char('#')) && !ours.contains(line))
            m_theirs->addItem(line);
    }
    if (m_ours->count() == 0)
        m_ours->addItem(core::L(QStringLiteral("leftOut.noneYet")));
    m_ours->setEnabled(!ours.isEmpty());
    m_remove->setEnabled(false);
}

void LeftOutDialog::removeSelected()
{
    QStringList lines;
    for (const QListWidgetItem *item : m_ours->selectedItems())
        lines.append(item->text());
    if (lines.isEmpty())
        return;
    m_remove->setEnabled(false);
    whenSucceeded(this, m_backend.stopLeavingOut(lines), [this] { reload(); });
}

} // namespace gitease::ui
