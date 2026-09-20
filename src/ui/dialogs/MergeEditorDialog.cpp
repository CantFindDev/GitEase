#include "ui/dialogs/MergeEditorDialog.h"
#include "core/i18n/Localization.h"

#include "core/fs/PathUtils.h"
#include "core/model/BringIn.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "ui/OperationFeedback.h"
#include "ui/dialogs/ErrorDialog.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollBar>
#include <QSplitter>
#include <QStackedWidget>
#include <QTextBlock>
#include <QVBoxLayout>

#include <memory>

namespace gitease::ui {
namespace {

const QColor kYoursColor(0x3d, 0x7a, 0xd6);
const QColor kTheirsColor(0xe0, 0x7b, 0x39);

QLabel *sideHeading(const QString &text, const QColor &color, QWidget *parent)
{
    auto *label = new QLabel(QStringLiteral("<span style=\"color:%1\">●</span> <b>%2</b>").arg(color.name(), text.toHtmlEscaped()), parent);
    label->setTextFormat(Qt::RichText);
    return label;
}

// Asks which group of lines goes first, showing both results so the choice is obvious.
class OrderDialog final : public QDialog {
public:
    OrderDialog(const core::MergeChunk &chunk, const core::ChunkChoice &choice, const QString &yoursLabel,
                const QString &theirsLabel, QWidget *parent)
        : QDialog(parent)
        , m_choice(choice)
    {
        setWindowTitle(core::L(QStringLiteral("mergeEditor.linesComeFirstQuestion")));
        auto *intro = new QLabel(core::L(QStringLiteral("mergeEditor.keptLinesBothVersionsPartFile")), this);
        intro->setWordWrap(true);

        const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        const auto preview = [&](bool theirsFirst) {
            core::ChunkChoice variant = m_choice;
            variant.theirsFirst = theirsFirst;
            auto *text = new QPlainTextEdit(core::MergeDocument::combine(chunk, variant).join(QLatin1Char('\n')), this);
            text->setReadOnly(true);
            text->setFont(mono);
            text->setMaximumHeight(150);
            return text;
        };
        m_yoursFirst = new QRadioButton(core::L(QStringLiteral("mergeEditor.yoursFirstTheirs"), {{QStringLiteral("yours"), yoursLabel}, {QStringLiteral("theirs"), theirsLabel}}), this);
        auto *theirsFirst = new QRadioButton(core::L(QStringLiteral("mergeEditor.theirsFirstYours"), {{QStringLiteral("theirs"), theirsLabel}, {QStringLiteral("yours"), yoursLabel}}), this);
        (m_choice.theirsFirst ? theirsFirst : m_yoursFirst)->setChecked(true);
        auto *group = new QButtonGroup(this);
        group->addButton(m_yoursFirst);
        group->addButton(theirsFirst);

        m_skipDuplicates = new QCheckBox(core::L(QStringLiteral("mergeEditor.lineReadsExactlySameBothVersions")), this);
        m_skipDuplicates->setChecked(m_choice.skipDuplicates);

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok, this);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);

        auto *layout = new QVBoxLayout(this);
        layout->addWidget(intro);
        layout->addSpacing(8);
        layout->addWidget(m_yoursFirst);
        layout->addWidget(preview(false));
        layout->addWidget(theirsFirst);
        layout->addWidget(preview(true));
        layout->addWidget(m_skipDuplicates);
        layout->addWidget(buttons);
        setMinimumWidth(560);
    }

    bool theirsFirst() const { return !m_yoursFirst->isChecked(); }
    bool skipDuplicates() const { return m_skipDuplicates->isChecked(); }

private:
    core::ChunkChoice m_choice;
    QRadioButton *m_yoursFirst;
    QCheckBox *m_skipDuplicates;
};

void fillSide(QListWidget *list, const QStringList &lines, const QList<bool> &ticked, const QString &emptyText)
{
    list->clear();
    for (int i = 0; i < lines.size(); ++i) {
        auto *item = new QListWidgetItem(lines[i].isEmpty() ? QStringLiteral(" ") : lines[i], list);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        item->setCheckState(i < ticked.size() && ticked[i] ? Qt::Checked : Qt::Unchecked);
    }
    if (lines.isEmpty()) {
        auto *item = new QListWidgetItem(emptyText, list);
        item->setFlags(Qt::NoItemFlags);
    }
}

QList<bool> tickedLines(const QListWidget *list, qsizetype count)
{
    QList<bool> ticked(count, false);
    for (int i = 0; i < count && i < list->count(); ++i)
        ticked[i] = list->item(i)->checkState() == Qt::Checked;
    return ticked;
}

} // namespace

MergeEditorDialog::MergeEditorDialog(core::IGitBackend &backend, const QString &path, const QString &yoursLabel,
                                     const QString &theirsLabel, QWidget *parent)
    : QDialog(parent)
    , m_backend(backend)
    , m_path(path)
    , m_yoursLabel(yoursLabel)
    , m_theirsLabel(theirsLabel)
    , m_pages(new QStackedWidget(this))
    , m_loading(new QLabel(core::L(QStringLiteral("mergeEditor.openingBothVersionsMore")), this))
    , m_partTitle(new QLabel(this))
    , m_before(new QLabel(this))
    , m_yours(new QListWidget(this))
    , m_theirs(new QListWidget(this))
    , m_keepNothing(new QCheckBox(core::L(QStringLiteral("mergeEditor.keepNoneTheseLinesRemovePart")), this))
    , m_order(new QLabel(this))
    , m_changeOrder(new QPushButton(core::L(QStringLiteral("mergeEditor.changeOrderMore")), this))
    , m_previous(new QPushButton(core::L(QStringLiteral("mergeEditor.previousPart")), this))
    , m_next(new QPushButton(core::L(QStringLiteral("mergeEditor.nextPart")), this))
    , m_result(new QPlainTextEdit(this))
    , m_editByHand(new QCheckBox(core::L(QStringLiteral("mergeEditor.letMeEditResultByHand")), this))
    , m_save(new QPushButton(core::L(QStringLiteral("mergeEditor.saveCombinedFile")), this))
{
    setWindowTitle(core::L(QStringLiteral("mergeEditor.combineFile"), {{QStringLiteral("file"), core::PathUtils::displayPath(path)}}));
    const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);

    auto *heading = new QLabel(core::L(QStringLiteral("mergeEditor.combineFileLineByLine"), {{QStringLiteral("file"), core::PathUtils::displayPath(path)}}), this);
    QFont headingFont = heading->font();
    headingFont.setBold(true);
    headingFont.setPointSizeF(headingFont.pointSizeF() * 1.3);
    heading->setFont(headingFont);
    auto *explanation = new QLabel(core::L(QStringLiteral("mergeEditor.yoursTheirsChangedSameLinesSome"), {{QStringLiteral("yours"), yoursLabel}, {QStringLiteral("theirs"), theirsLabel}}), this);
    explanation->setWordWrap(true);

    // ---- The current part: yours | theirs ----
    QFont partFont = m_partTitle->font();
    partFont.setBold(true);
    m_partTitle->setFont(partFont);
    m_before->setWordWrap(true);
    m_before->setForegroundRole(QPalette::PlaceholderText);
    m_before->setTextInteractionFlags(Qt::TextSelectableByMouse);
    connect(m_previous, &QPushButton::clicked, this, [this] { showPart(m_part - 1); });
    connect(m_next, &QPushButton::clicked, this, [this] { showPart(m_part + 1); });
    auto *useAllYours = new QPushButton(core::L(QStringLiteral("mergeEditor.useAllYours"), {{QStringLiteral("yours"), yoursLabel}}), this);
    auto *useAllTheirs = new QPushButton(core::L(QStringLiteral("mergeEditor.useAllTheirs"), {{QStringLiteral("theirs"), theirsLabel}}), this);
    useAllYours->setToolTip(core::L(QStringLiteral("mergeEditor.tickEveryLineSideEveryPart")));
    useAllTheirs->setToolTip(core::L(QStringLiteral("mergeEditor.tickEveryLineSideEveryPart")));
    connect(useAllYours, &QPushButton::clicked, this, [this] { setWholeSide(true); });
    connect(useAllTheirs, &QPushButton::clicked, this, [this] { setWholeSide(false); });

    auto *navigation = new QHBoxLayout;
    navigation->addWidget(m_partTitle);
    navigation->addStretch();
    navigation->addWidget(m_previous);
    navigation->addWidget(m_next);
    navigation->addSpacing(16);
    navigation->addWidget(useAllYours);
    navigation->addWidget(useAllTheirs);

    for (QListWidget *list : {m_yours, m_theirs}) {
        list->setFont(mono);
        list->setSelectionMode(QAbstractItemView::NoSelection);
        list->setUniformItemSizes(true);
        connect(list, &QListWidget::itemChanged, this, &MergeEditorDialog::onLineToggled);
        // Clicking anywhere on a line toggles it, not just the small box (which toggles by itself).
        auto pressedState = std::make_shared<Qt::CheckState>(Qt::Unchecked);
        connect(list, &QListWidget::itemPressed, this, [pressedState](QListWidgetItem *item) { *pressedState = item->checkState(); });
        connect(list, &QListWidget::itemClicked, this, [pressedState](QListWidgetItem *item) {
            if (item->flags().testFlag(Qt::ItemIsUserCheckable) && item->checkState() == *pressedState)
                item->setCheckState(*pressedState == Qt::Checked ? Qt::Unchecked : Qt::Checked);
        });
    }
    const auto sideColumn = [this](QListWidget *list, const QString &label, const QColor &color) {
        auto *column = new QWidget(this);
        auto *layout = new QVBoxLayout(column);
        layout->setContentsMargins(0, 0, 0, 0);
        auto *tickAll = new QPushButton(core::L(QStringLiteral("mergeEditor.tickAll")), column);
        auto *untickAll = new QPushButton(core::L(QStringLiteral("mergeEditor.untickAll")), column);
        connect(tickAll, &QPushButton::clicked, this, [list] {
            for (int i = 0; i < list->count(); ++i) {
                if (list->item(i)->flags().testFlag(Qt::ItemIsUserCheckable))
                    list->item(i)->setCheckState(Qt::Checked);
            }
        });
        connect(untickAll, &QPushButton::clicked, this, [list] {
            for (int i = 0; i < list->count(); ++i) {
                if (list->item(i)->flags().testFlag(Qt::ItemIsUserCheckable))
                    list->item(i)->setCheckState(Qt::Unchecked);
            }
        });
        auto *header = new QHBoxLayout;
        header->addWidget(sideHeading(label, color, column));
        header->addStretch();
        header->addWidget(tickAll);
        header->addWidget(untickAll);
        layout->addLayout(header);
        layout->addWidget(list, 1);
        return column;
    };
    auto *sides = new QSplitter(Qt::Horizontal, this);
    sides->addWidget(sideColumn(m_yours, yoursLabel, kYoursColor));
    sides->addWidget(sideColumn(m_theirs, theirsLabel, kTheirsColor));
    sides->setChildrenCollapsible(false);

    connect(m_keepNothing, &QCheckBox::toggled, this, [this](bool checked) {
        if (m_filling || m_conflicts.isEmpty())
            return;
        m_choices[m_conflicts[m_part]].keepNothing = checked;
        refreshResult();
    });
    connect(m_changeOrder, &QPushButton::clicked, this, [this] {
        if (!m_conflicts.isEmpty())
            askOrder(m_conflicts[m_part]);
    });
    auto *options = new QHBoxLayout;
    options->addWidget(m_keepNothing);
    options->addStretch();
    options->addWidget(m_order);
    options->addWidget(m_changeOrder);

    auto *partBox = new QWidget(this);
    auto *partLayout = new QVBoxLayout(partBox);
    partLayout->setContentsMargins(0, 0, 0, 0);
    partLayout->addLayout(navigation);
    partLayout->addWidget(m_before);
    partLayout->addWidget(sides, 1);
    partLayout->addLayout(options);

    // ---- The result ----
    auto *resultBox = new QWidget(this);
    auto *resultLayout = new QVBoxLayout(resultBox);
    resultLayout->setContentsMargins(0, 0, 0, 0);
    auto *resultHeader = new QHBoxLayout;
    auto *resultTitle = new QLabel(core::L(QStringLiteral("mergeEditor.bResultBFileSaved")), resultBox);
    resultHeader->addWidget(resultTitle);
    resultHeader->addStretch();
    resultHeader->addWidget(m_editByHand);
    m_result->setFont(mono);
    m_result->setReadOnly(true);
    m_result->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_editByHand->setToolTip(core::L(QStringLiteral("mergeEditor.typeResultDirectlyTicksAboveNo")));
    connect(m_editByHand, &QCheckBox::toggled, this, [this](bool byHand) {
        m_result->setReadOnly(!byHand);
        m_yours->setEnabled(!byHand);
        m_theirs->setEnabled(!byHand);
        m_keepNothing->setEnabled(!byHand);
        if (!byHand)
            refreshResult();
        updateButtons();
    });
    connect(m_result, &QPlainTextEdit::textChanged, this, &MergeEditorDialog::updateButtons);
    resultLayout->addLayout(resultHeader);
    resultLayout->addWidget(m_result, 1);

    auto *editor = new QSplitter(Qt::Vertical, this);
    editor->addWidget(partBox);
    editor->addWidget(resultBox);
    editor->setStretchFactor(0, 3);
    editor->setStretchFactor(1, 2);
    editor->setChildrenCollapsible(false);

    m_loading->setAlignment(Qt::AlignCenter);
    m_pages->addWidget(m_loading);
    m_pages->addWidget(editor);

    auto *cancel = new QPushButton(core::L(QStringLiteral("mergeEditor.cancel")), this);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    m_save->setDefault(true);
    connect(m_save, &QPushButton::clicked, this, &MergeEditorDialog::save);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(m_save);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(heading);
    layout->addWidget(explanation);
    layout->addWidget(m_pages, 1);
    layout->addLayout(buttons);
    resize(1100, 780);
    m_save->setEnabled(false);
    load();
}

void MergeEditorDialog::load()
{
    QPointer<MergeEditorDialog> self(this);
    auto file = std::make_shared<core::ConflictFile>();
    onFinished(this, m_backend.loadConflict(m_path, [file](const core::ConflictFile &loaded) { *file = loaded; }),
        [self, file] {
            if (!self)
                return;
            std::optional<core::MergeDocument> document;
            if (!file->binary && !file->yoursDeleted && !file->theirsDeleted)
                document = core::MergeDocument::parse(file->diff3, file->yours);
            if (!document) {
                emit self->notText();
                self->reject();
                return;
            }
            self->m_document = *document;
            self->m_choices = self->m_document.emptyChoices();
            self->m_conflicts = self->m_document.conflictIndexes();
            self->m_orderAsked = QList<bool>(self->m_document.chunks.size(), false);
            self->m_pages->setCurrentIndex(1);
            if (self->m_conflicts.isEmpty()) {
                self->m_partTitle->setText(core::L(QStringLiteral("mergeEditor.gitCombinedEverythingAlreadyJustSave")));
                self->m_yours->setEnabled(false);
                self->m_theirs->setEnabled(false);
                self->refreshResult();
                return;
            }
            self->showPart(0);
        },
        [self](const core::UserFacingError &error) {
            if (!self)
                return;
            if (error.isError())
                ErrorDialog::showError(error, self);
            self->reject();
        });
}

void MergeEditorDialog::showPart(int partNumber)
{
    if (m_conflicts.isEmpty())
        return;
    m_part = qBound(0, partNumber, int(m_conflicts.size()) - 1);
    const int chunkIndex = m_conflicts[m_part];
    const core::MergeChunk &chunk = m_document.chunks[chunkIndex];
    const core::ChunkChoice &choice = m_choices[chunkIndex];

    m_filling = true;
    fillSide(m_yours, chunk.yours, choice.yours, core::L(QStringLiteral("mergeEditor.yoursRemovedTheseLines"), {{QStringLiteral("yours"), m_yoursLabel}}));
    fillSide(m_theirs, chunk.theirs, choice.theirs, core::L(QStringLiteral("mergeEditor.theirsRemovedTheseLines"), {{QStringLiteral("theirs"), m_theirsLabel}}));
    m_keepNothing->setChecked(choice.keepNothing);
    m_filling = false;

    const QString before = chunk.base.isEmpty() ? core::L(QStringLiteral("mergeEditor.nothingBothAddedNewLinesHere")) : chunk.base.join(QStringLiteral("  ⏎  "));
    m_before->setText(core::L(QStringLiteral("mergeEditor.beforeEitherChangePartReadBefore"), {{QStringLiteral("before"), before}}));
    m_previous->setEnabled(m_part > 0);
    m_next->setEnabled(m_part + 1 < m_conflicts.size());
    refreshResult();
}

void MergeEditorDialog::onLineToggled()
{
    if (m_filling || m_conflicts.isEmpty())
        return;
    const int chunkIndex = m_conflicts[m_part];
    const core::MergeChunk &chunk = m_document.chunks[chunkIndex];
    core::ChunkChoice &choice = m_choices[chunkIndex];
    choice.yours = tickedLines(m_yours, chunk.yours.size());
    choice.theirs = tickedLines(m_theirs, chunk.theirs.size());
    if (choice.anyYours() || choice.anyTheirs()) {
        const QSignalBlocker blocker(m_keepNothing);
        choice.keepNothing = false;
        m_keepNothing->setChecked(false);
    }
    refreshResult();
    if (choice.anyYours() && choice.anyTheirs() && !m_orderAsked[chunkIndex]) {
        // Deferred: the click that ticked the line finishes first.
        QMetaObject::invokeMethod(this, [this, chunkIndex] { askOrder(chunkIndex); }, Qt::QueuedConnection);
    }
}

void MergeEditorDialog::askOrder(int chunkIndex)
{
    m_orderAsked[chunkIndex] = true;
    core::ChunkChoice &choice = m_choices[chunkIndex];
    OrderDialog dialog(m_document.chunks[chunkIndex], choice, m_yoursLabel, m_theirsLabel, this);
    if (dialog.exec() == QDialog::Accepted) {
        choice.theirsFirst = dialog.theirsFirst();
        choice.skipDuplicates = dialog.skipDuplicates();
    }
    refreshResult();
}

void MergeEditorDialog::setWholeSide(bool yours)
{
    m_choices = m_document.allFrom(yours);
    m_orderAsked.fill(true);
    showPart(m_part);
}

void MergeEditorDialog::refreshResult()
{
    int decided = 0;
    for (int chunkIndex : std::as_const(m_conflicts))
        decided += m_choices[chunkIndex].isDecided() ? 1 : 0;
    if (!m_conflicts.isEmpty()) {
        m_partTitle->setText(core::L(QStringLiteral("mergeEditor.partPartCountDecidedCountDecided"), {{QStringLiteral("part"), m_part + 1}, {QStringLiteral("count"), m_conflicts.size()}, {QStringLiteral("decided"), decided}}));
        const core::ChunkChoice &choice = m_choices[m_conflicts[m_part]];
        const bool both = choice.anyYours() && choice.anyTheirs();
        m_order->setText(both ? core::L(QStringLiteral("mergeEditor.orderTheirsFirst"), {{QStringLiteral("theirs"), choice.theirsFirst ? m_theirsLabel : m_yoursLabel}}) : QString());
        m_order->setVisible(both);
        m_changeOrder->setVisible(both);
    }
    if (m_editByHand->isChecked())
        return;

    // Build the preview; undecided parts show a clear placeholder instead of silently vanishing.
    QStringList lines;
    int currentStart = -1;
    int currentEnd = -1;
    for (int i = 0; i < m_document.chunks.size(); ++i) {
        const core::MergeChunk &chunk = m_document.chunks[i];
        const bool isCurrent = !m_conflicts.isEmpty() && i == m_conflicts[m_part];
        if (isCurrent)
            currentStart = int(lines.size());
        if (chunk.kind == core::MergeChunk::Kind::Settled) {
            lines += chunk.lines;
        } else if (!m_choices[i].isDecided()) {
            lines.append(core::L(QStringLiteral("mergeEditor.partPartNotDecidedYetTick"), {{QStringLiteral("part"), m_conflicts.indexOf(i) + 1}}));
        } else {
            lines += core::MergeDocument::combine(chunk, m_choices[i]);
        }
        if (isCurrent)
            currentEnd = int(lines.size());
    }
    const int scroll = m_result->verticalScrollBar()->value();
    {
        const QSignalBlocker blocker(m_result);
        m_result->setPlainText(lines.join(QLatin1Char('\n')));
    }
    m_result->verticalScrollBar()->setValue(scroll);

    // Highlight the part being edited and scroll it into view.
    QList<QTextEdit::ExtraSelection> highlights;
    if (currentStart >= 0) {
        QColor tint = palette().color(QPalette::Highlight);
        tint.setAlpha(60);
        for (int line = currentStart; line < std::max(currentEnd, currentStart + 1); ++line) {
            QTextEdit::ExtraSelection selection;
            selection.format.setBackground(tint);
            selection.format.setProperty(QTextFormat::FullWidthSelection, true);
            selection.cursor = QTextCursor(m_result->document()->findBlockByNumber(line));
            highlights.append(selection);
        }
        QTextCursor cursor(m_result->document()->findBlockByNumber(currentStart));
        m_result->setTextCursor(cursor);
        m_result->ensureCursorVisible();
    }
    m_result->setExtraSelections(highlights);
    updateButtons();
}

void MergeEditorDialog::updateButtons()
{
    if (m_pages->currentIndex() != 1) {
        m_save->setEnabled(false);
        return;
    }
    if (m_editByHand->isChecked()) {
        m_save->setEnabled(!m_result->toPlainText().contains(QStringLiteral("⚠ ─── part ")));
        m_save->setToolTip(m_save->isEnabled() ? QString() : core::L(QStringLiteral("mergeEditor.removeNotDecidedYetLinesFirst")));
        return;
    }
    const bool allDecided = std::all_of(m_conflicts.cbegin(), m_conflicts.cend(),
                                        [this](int chunkIndex) { return m_choices[chunkIndex].isDecided(); });
    m_save->setEnabled(allDecided);
    m_save->setToolTip(allDecided ? QString() : core::L(QStringLiteral("mergeEditor.decideEveryPartFirstTickLines")));
}

void MergeEditorDialog::save()
{
    QByteArray content;
    if (m_editByHand->isChecked()) {
        QString text = m_result->toPlainText();
        text.replace(QLatin1Char('\n'), m_document.lineEnding);
        if (m_document.endsWithNewline && !text.isEmpty() && !text.endsWith(m_document.lineEnding))
            text += m_document.lineEnding;
        content = text.toUtf8();
    } else {
        content = m_document.result(m_choices);
    }
    m_save->setEnabled(false);
    QPointer<MergeEditorDialog> self(this);
    onFinished(this, m_backend.resolveConflictWithContent(m_path, content), [self] {
        if (self)
            self->accept();
    }, [self](const core::UserFacingError &error) {
        if (!self)
            return;
        if (error.isError())
            ErrorDialog::showError(error, self);
        self->updateButtons();
    });
}

} // namespace gitease::ui
