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
    const auto readable = [&locale](qint64 bytes) {
        return locale.formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
    };

    // Both sides: say what it was and what it is now, and by how much it moved. One size on its own
    // tells a person nothing about what their change did.
    if (diff.beforeSize >= 0 && diff.afterSize >= 0) {
        QString summary = core::L(QStringLiteral("preview.sizeWasNow"),
                                  {{QStringLiteral("before"), readable(diff.beforeSize)},
                                   {QStringLiteral("after"), readable(diff.afterSize)}});
        const qint64 difference = diff.afterSize - diff.beforeSize;
        QString change;
        if (difference > 0)
            change = core::L(QStringLiteral("preview.sizeBiggerBy"), {{QStringLiteral("size"), readable(difference)}});
        else if (difference < 0)
            change = core::L(QStringLiteral("preview.sizeSmallerBy"), {{QStringLiteral("size"), readable(-difference)}});
        else
            change = core::L(QStringLiteral("preview.sizeSame"));
        return summary + QStringLiteral("   ·   ") + change;
    }

    if (diff.beforeSize >= 0)
        return core::L(QStringLiteral("preview.sizeBefore"), {{QStringLiteral("size"), readable(diff.beforeSize)}});
    if (diff.afterSize >= 0)
        return core::L(QStringLiteral("preview.sizeNow"), {{QStringLiteral("size"), readable(diff.afterSize)}});
    return {};
}

} // namespace

DiffView::DiffView(QWidget *parent)
    : QWidget(parent)
    , m_breadcrumb(new QLabel(this))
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
    m_breadcrumb->setTextFormat(Qt::RichText);
    m_breadcrumb->setWordWrap(true);
    m_breadcrumb->hide();
    m_caption->setForegroundRole(QPalette::PlaceholderText);
    m_caption->hide();
    layout->addWidget(m_breadcrumb);
    layout->addWidget(m_caption);
    layout->addWidget(m_stack);

    showMessage(core::L(QStringLiteral("preview.selectFileSeeWhatChanged")));
}

void DiffView::setPath(const QString &repoRelativePath)
{
    if (repoRelativePath.isEmpty()) {
        m_breadcrumb->clear();
        m_breadcrumb->hide();
        return;
    }
    // The folders quietly, the file itself in bold: where it lives, without a full path to read.
    const QStringList parts = repoRelativePath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    const QColor muted = themeColor(QStringLiteral("color.text.muted"));
    QStringList pieces;
    for (int i = 0; i + 1 < parts.size(); ++i)
        pieces << parts.at(i).toHtmlEscaped();
    QString trail;
    if (!pieces.isEmpty()) {
        trail = QStringLiteral("<span style=\"color:%1\">%2 › </span>")
                    .arg(muted.name(), pieces.join(QStringLiteral(" › ")));
    }
    m_breadcrumb->setText(trail + QStringLiteral("<b>%1</b>").arg(parts.last().toHtmlEscaped()));
    m_breadcrumb->setToolTip(core::PathUtils::displayPath(repoRelativePath));
    m_breadcrumb->show();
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
