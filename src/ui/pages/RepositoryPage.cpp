#include "ui/pages/RepositoryPage.h"

#include "core/fs/PathUtils.h"
#include "core/model/ChangedFilesModel.h"
#include "core/service/RepositoryState.h"
#include "ui/widgets/ChangedFilesDelegate.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QPushButton>
#include <QVBoxLayout>

namespace gitease::ui {

RepositoryPage::RepositoryPage(core::RepositoryState &state, QWidget *parent)
    : QWidget(parent)
    , m_state(state)
    , m_projectName(new QLabel(this))
    , m_projectPath(new QLabel(this))
    , m_warning(new QLabel(this))
    , m_summary(new QLabel(this))
    , m_files(new QListView(this))
    , m_emptyState(new QLabel(this))
{
    QFont nameFont = m_projectName->font();
    nameFont.setPointSizeF(nameFont.pointSizeF() * 1.5);
    nameFont.setBold(true);
    m_projectName->setFont(nameFont);
    m_projectPath->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_projectPath->setForegroundRole(QPalette::PlaceholderText);

    auto *showFolder = new QPushButton(tr("Show in folder"), this);
    connect(showFolder, &QPushButton::clicked, this, &RepositoryPage::showFolderRequested);

    auto *headerText = new QVBoxLayout;
    headerText->addWidget(m_projectName);
    headerText->addWidget(m_projectPath);
    auto *header = new QHBoxLayout;
    header->addLayout(headerText, 1);
    header->addWidget(showFolder, 0, Qt::AlignTop);

    // Translucent amber reads well on both light and dark backgrounds.
    m_warning->setStyleSheet(QStringLiteral(
        "QLabel { background: rgba(208,138,16,0.18); border: 1px solid rgba(208,138,16,0.6);"
        " border-radius: 6px; padding: 8px; }"));
    m_warning->setWordWrap(true);
    m_warning->hide();

    QFont summaryFont = m_summary->font();
    summaryFont.setBold(true);
    m_summary->setFont(summaryFont);

    m_files->setModel(state.changedFiles());
    m_files->setItemDelegate(new ChangedFilesDelegate(m_files));
    m_files->setUniformItemSizes(true);
    m_files->setSelectionMode(QAbstractItemView::ExtendedSelection);

    m_emptyState->setText(tr("Nothing has changed since your last snapshot."));
    m_emptyState->setAlignment(Qt::AlignCenter);
    m_emptyState->setForegroundRole(QPalette::PlaceholderText);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(header);
    layout->addWidget(m_warning);
    layout->addSpacing(8);
    layout->addWidget(m_summary);
    layout->addWidget(m_files, 1);
    layout->addWidget(m_emptyState, 1);

    connect(&state, &core::RepositoryState::opened, this, &RepositoryPage::onOpened);
    connect(&state, &core::RepositoryState::statusChanged, this, &RepositoryPage::onStatusChanged);
    onOpened();
}

void RepositoryPage::onOpened()
{
    const QString root = m_state.root();
    m_projectName->setText(QFileInfo(root).fileName());
    m_projectPath->setText(core::PathUtils::displayPath(root));
    onStatusChanged();
}

void RepositoryPage::onStatusChanged()
{
    const bool loaded = m_state.hasStatus();
    const qsizetype count = m_state.status().files.size();

    m_summary->setText(!loaded ? tr("Looking for changes…")
                               : tr("%n changed file(s)", nullptr, int(count)));
    m_files->setVisible(count > 0);
    m_emptyState->setVisible(loaded && count == 0);

    const QList<QStringList> collisions = m_state.caseCollisions();
    if (collisions.isEmpty()) {
        m_warning->hide();
        return;
    }
    QStringList examples;
    for (const QStringList &group : collisions)
        examples.append(group.join(QStringLiteral(" / ")));
    m_warning->setText(
        tr("Some file names differ only in capital letters: %1. Windows and most Macs treat these "
           "as the same file, which can confuse teammates. Keep just one spelling.")
            .arg(examples.join(QStringLiteral(", "))));
    m_warning->show();
}

} // namespace gitease::ui
