#include "ui/widgets/DiffView.h"
#include "core/i18n/Localization.h"

#include "core/fs/PathUtils.h"
#include "ui/widgets/ImageCompareView.h"
#include "ui/widgets/TextDiffView.h"
#include "ui/theme/Theme.h"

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
        parts << core::L(QStringLiteral("preview.sizeBefore"),
                        {{QStringLiteral("size"), locale.formattedDataSize(diff.beforeSize, 1, QLocale::DataSizeTraditionalFormat)}});
    if (diff.afterSize >= 0)
        parts << core::L(QStringLiteral("preview.sizeNow"),
                        {{QStringLiteral("size"), locale.formattedDataSize(diff.afterSize, 1, QLocale::DataSizeTraditionalFormat)}});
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
    QFont titleFont = themeFont(QStringLiteral("lg"));
    titleFont.setBold(true);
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
    messageLayout->setContentsMargins(themeSpace(QStringLiteral("xl")), themeSpace(QStringLiteral("lg")),
                                      themeSpace(QStringLiteral("xl")), themeSpace(QStringLiteral("lg")));

    m_stack->addWidget(m_messagePage);
    m_stack->addWidget(m_text);
    m_stack->addWidget(m_images);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_caption->setForegroundRole(QPalette::PlaceholderText);
    m_caption->hide();
    layout->addWidget(m_caption);
    layout->addWidget(m_stack);

    showMessage(core::L(QStringLiteral("preview.selectFileSeeWhatChanged")));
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
    showMessage(core::L(QStringLiteral("preview.loadingPreviewMore")));
}

void DiffView::showDiff(const core::FileDiff &diff)
{
    using Kind = core::FileDiff::Kind;
    const bool labelled = !diff.beforeLabel.isEmpty();
    const auto showCaption = [this, &diff, labelled] {
        m_caption->setText(core::L(QStringLiteral("preview.sideSide"), {{QStringLiteral("side"), diff.beforeLabel}, {QStringLiteral("side2"), diff.afterLabel}}));
        m_caption->setVisible(labelled);
    };
    switch (diff.kind) {
    case Kind::Text:
        if (diff.hunks.isEmpty()) {
            showMessage(core::L(QStringLiteral("preview.fileEmpty")));
            return;
        }
        m_text->showHunks(diff.hunks);
        m_stack->setCurrentWidget(m_text);
        showCaption();
        return;
    case Kind::Image:
        m_images->showImages(diff.beforeData, diff.beforeSize, diff.afterData, diff.afterSize,
                             labelled ? diff.beforeLabel : core::L(QStringLiteral("preview.before")), labelled ? diff.afterLabel : core::L(QStringLiteral("preview.now")));
        m_stack->setCurrentWidget(m_images);
        return;
    case Kind::Binary:
        showMessage(core::L(QStringLiteral("preview.noPreviewKindFile")), sizeSummary(diff));
        return;
    case Kind::TooLarge:
        showMessage(core::L(QStringLiteral("preview.fileTooBigPreview")), sizeSummary(diff));
        return;
    case Kind::LineEndingsOnly:
        showMessage(core::L(QStringLiteral("preview.onlyInvisibleLineEndingsChanged")),
                    core::L(QStringLiteral("preview.textSameOftenHappensWhenFile")));
        return;
    case Kind::PermissionsOnly:
        showMessage(core::L(QStringLiteral("preview.onlyFilesPermissionsChanged")),
                    core::L(QStringLiteral("preview.contentSameOnlyWhetherRunProgram")));
        return;
    case Kind::RenameOnly:
        showMessage(core::L(QStringLiteral("preview.renamedWithoutOtherChanges")),
                    core::L(QStringLiteral("preview.previouslyFile"), {{QStringLiteral("file"), core::PathUtils::displayPath(diff.file.originalPath)}}));
        return;
    case Kind::Conflicted:
        showMessage(core::L(QStringLiteral("preview.bothSidesChangedFile")),
                    core::L(QStringLiteral("preview.chooseVersionKeepButtonsAbove")));
        return;
    case Kind::NoChanges:
        showMessage(core::L(QStringLiteral("preview.nothingShow")), core::L(QStringLiteral("preview.fileHasNoVisibleChangesRight")));
        return;
    }
}

} // namespace gitease::ui
