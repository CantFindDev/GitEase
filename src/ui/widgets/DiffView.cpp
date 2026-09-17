#include "ui/widgets/DiffView.h"

#include "core/fs/PathUtils.h"
#include "ui/widgets/ImageCompareView.h"
#include "ui/widgets/TextDiffView.h"

#include <QLabel>
#include <QLocale>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

QString sizeSummary(const core::FileDiff &diff)
{
    const QLocale locale;
    QStringList parts;
    if (diff.beforeSize >= 0)
        parts << DiffView::tr("Before: %1").arg(locale.formattedDataSize(diff.beforeSize, 1, QLocale::DataSizeTraditionalFormat));
    if (diff.afterSize >= 0)
        parts << DiffView::tr("Now: %1").arg(locale.formattedDataSize(diff.afterSize, 1, QLocale::DataSizeTraditionalFormat));
    return parts.join(QStringLiteral("   ·   "));
}

} // namespace

DiffView::DiffView(QWidget *parent)
    : QWidget(parent)
    , m_caption(new QLabel(this))
    , m_stack(new QStackedWidget(this))
    , m_messagePage(new QWidget(m_stack))
    , m_messageTitle(new QLabel(m_messagePage))
    , m_messageDetails(new QLabel(m_messagePage))
    , m_text(new TextDiffView(m_stack))
    , m_images(new ImageCompareView(m_stack))
{
    QFont titleFont = m_messageTitle->font();
    titleFont.setBold(true);
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.15);
    m_messageTitle->setFont(titleFont);
    m_messageTitle->setAlignment(Qt::AlignCenter);
    m_messageTitle->setWordWrap(true);
    m_messageDetails->setAlignment(Qt::AlignCenter);
    m_messageDetails->setWordWrap(true);
    m_messageDetails->setForegroundRole(QPalette::PlaceholderText);

    auto *messageLayout = new QVBoxLayout(m_messagePage);
    messageLayout->addStretch();
    messageLayout->addWidget(m_messageTitle);
    messageLayout->addWidget(m_messageDetails);
    messageLayout->addStretch();
    messageLayout->setContentsMargins(32, 16, 32, 16);

    m_stack->addWidget(m_messagePage);
    m_stack->addWidget(m_text);
    m_stack->addWidget(m_images);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_caption->setForegroundRole(QPalette::PlaceholderText);
    m_caption->hide();
    layout->addWidget(m_caption);
    layout->addWidget(m_stack);

    showMessage(tr("Select a file to see what changed"));
}

void DiffView::showMessage(const QString &title, const QString &details)
{
    m_messageTitle->setText(title);
    m_messageDetails->setText(details);
    m_messageDetails->setVisible(!details.isEmpty());
    m_caption->hide();
    m_stack->setCurrentWidget(m_messagePage);
}

void DiffView::showLoading()
{
    showMessage(tr("Loading preview…"));
}

void DiffView::showDiff(const core::FileDiff &diff)
{
    using Kind = core::FileDiff::Kind;
    const bool labelled = !diff.beforeLabel.isEmpty();
    const auto showCaption = [this, &diff, labelled] {
        m_caption->setText(tr("−  %1          +  %2").arg(diff.beforeLabel, diff.afterLabel));
        m_caption->setVisible(labelled);
    };
    switch (diff.kind) {
    case Kind::Text:
        if (diff.hunks.isEmpty()) {
            showMessage(tr("This file is empty"));
            return;
        }
        m_text->showHunks(diff.hunks);
        m_stack->setCurrentWidget(m_text);
        showCaption();
        return;
    case Kind::Image:
        m_images->showImages(diff.beforeData, diff.beforeSize, diff.afterData, diff.afterSize,
                             labelled ? diff.beforeLabel : tr("Before"), labelled ? diff.afterLabel : tr("Now"));
        m_stack->setCurrentWidget(m_images);
        return;
    case Kind::Binary:
        showMessage(tr("No preview for this kind of file"), sizeSummary(diff));
        return;
    case Kind::TooLarge:
        showMessage(tr("This file is too big to preview"), sizeSummary(diff));
        return;
    case Kind::LineEndingsOnly:
        showMessage(tr("Only invisible line endings changed"),
                    tr("The text is the same. This often happens when a file is saved on a different kind "
                       "of computer (Windows, Mac or Linux)."));
        return;
    case Kind::PermissionsOnly:
        showMessage(tr("Only the file's permissions changed"),
                    tr("The content is the same; only whether it can be run as a program changed."));
        return;
    case Kind::RenameOnly:
        showMessage(tr("Renamed without other changes"),
                    tr("Previously \"%1\".").arg(core::PathUtils::displayPath(diff.file.originalPath)));
        return;
    case Kind::Conflicted:
        showMessage(tr("Both sides changed this file"),
                    tr("Choose which version to keep with the buttons above."));
        return;
    case Kind::NoChanges:
        showMessage(tr("Nothing to show"), tr("This file has no visible changes right now."));
        return;
    }
}

} // namespace gitease::ui
