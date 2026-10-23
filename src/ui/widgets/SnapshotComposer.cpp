#include "ui/tutorial/TourAnchor.h"
#include "ui/widgets/TagPicker.h"
#include "ui/components/Inputs.h"
#include "ui/shell/Shortcuts.h"
#include "ui/TagLook.h"
#include "ui/widgets/SnapshotComposer.h"
#include "core/model/SnapshotTags.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/FileRefCompleter.h"
#include "ui/components/FlowLayout.h"
#include "ui/components/MentionCompleter.h"
#include "ui/components/Paint.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"

#include <QAbstractTextDocumentLayout>
#include <QActionGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QSignalBlocker>
#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QResizeEvent>
#include <QTextDocument>
#include <QToolTip>
#include <QVariantAnimation>
#include <QVBoxLayout>

#include <cstdlib>
#include <limits>

namespace gitease::ui {
namespace {

// The description is two lines tall at rest and grows to six before it scrolls (docs/ui/05 §1a).
constexpr int kDescriptionMinLines = 7;
// GitHub cuts a snapshot title longer than this off with "…" in its lists.
constexpr int kTitleMaxLength = 72;
// The description grows with its text until it is this share of the window's height, then
// scrolls, so the buttons and the file list below always keep their room.
constexpr double kDescriptionMostOfView = 0.5;
// In a short window the resting height is at most this share of it, so the file list keeps some room.
constexpr double kDescriptionRestMostOfView = 0.15;
// Dragged by hand the description may be as short as this, and take this much of the window.
constexpr int kDescriptionDragMinLines = 2;
constexpr double kDescriptionDragMostOfView = 0.75;

/// The band along the composer's bottom edge that holds the resize grip.
int gripBand()
{
    return themeSpace(QStringLiteral("lg")) + themeSpace(QStringLiteral("xs"));
}

// Lets a text field sit on the card's surface instead of drawing a box of its own.
void makeFrameless(QWidget *field)
{
    QPalette palette = field->palette();
    palette.setColor(QPalette::Base, Qt::transparent);
    field->setPalette(palette);
    field->setAutoFillBackground(false);
}

} // namespace

SnapshotComposer::SnapshotComposer(QWidget *parent)
    : QWidget(parent)
    , m_tag(new ChipComboBox(this))
    , m_scope(new QLineEdit(this))
    , m_breaking(new Switch(core::L(QStringLiteral("composer.breaking")), this))
    , m_title(new QLineEdit(this))
    , m_description(new QPlainTextEdit(this))
    , m_hint(new QLabel(this))
    , m_addNote(new PillButton(core::L(QStringLiteral("composer.leaveNote")), PillButton::Variant::Secondary, this))
    , m_noteBox(new QWidget(this))
    , m_note(new QLineEdit(m_noteBox))
    , m_confirmNote(new PillButton(core::L(QStringLiteral("composer.confirmNote")), PillButton::Variant::Secondary, m_noteBox))
    , m_mentions(new MentionCompleter(m_note))
    , m_fileRefs(new FileRefCompleter(m_note))
    , m_save(new SplitButton(core::L(QStringLiteral("composer.saveSnapshot")), core::L(QStringLiteral("composer.menuName")), this))
{
    QFont titleFont = themeFont(QStringLiteral("lg"));
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    m_title->setFrame(false);
    m_title->setMaxLength(kTitleMaxLength);
    makeFrameless(m_title);
    m_title->setPlaceholderText(core::L(QStringLiteral("composer.titlePlaceholder")));
    m_title->setAccessibleName(core::L(QStringLiteral("composer.titlePlaceholder")));
    m_title->installEventFilter(this);
    markTourAnchor(m_title, QStringLiteral("composer.title"));
    markTourAnchor(m_tag, QStringLiteral("composer.convention"));
    markTourAnchor(m_save, QStringLiteral("composer.save"));

    m_tag->setAccessibleName(core::L(QStringLiteral("composer.tagName")));
    m_tag->setFilterPlaceholder(core::L(QStringLiteral("tagPicker.filterConventions")));
    m_tag->setToolTip(core::L(QStringLiteral("composer.tagHint")));
    m_tag->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    fillTags();
    m_scope->setPlaceholderText(core::L(QStringLiteral("composer.scopePlaceholder")));
    m_scope->setAccessibleName(core::L(QStringLiteral("composer.scopePlaceholder")));
    m_scope->setToolTip(core::L(QStringLiteral("composer.scopeHint")));
    m_breaking->setToolTip(core::L(QStringLiteral("composer.breakingHint")));
    for (QWidget *extra : {static_cast<QWidget *>(m_scope), static_cast<QWidget *>(m_breaking)})
        extra->hide();
    connect(m_tag, &QComboBox::currentIndexChanged, this, [this] {
        updateTagExtras();
        if (!m_restoringDraft)
            emit draftChanged();
    });
    connect(m_scope, &QLineEdit::textChanged, this, [this] {
        if (!m_restoringDraft)
            emit draftChanged();
    });
    connect(m_breaking, &Switch::toggled, this, [this] {
        if (!m_restoringDraft)
            emit draftChanged();
    });
    connect(&Theme::instance(), &Theme::changed, this, &SnapshotComposer::fillTags);
    m_preview = new QLabel(this);
    m_preview->setFont(themeMonoFont(QStringLiteral("sm")));
    m_preview->setForegroundRole(QPalette::PlaceholderText);
    m_preview->setToolTip(core::L(QStringLiteral("composer.previewHint")));
    m_preview->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_preview->hide();
    for (auto *field : {static_cast<QObject *>(m_tag), static_cast<QObject *>(m_scope), static_cast<QObject *>(m_breaking),
                        static_cast<QObject *>(m_title)}) {
        if (auto *combo = qobject_cast<QComboBox *>(field))
            connect(combo, &QComboBox::currentIndexChanged, this, &SnapshotComposer::updatePreview);
        else if (auto *line = qobject_cast<QLineEdit *>(field))
            connect(line, &QLineEdit::textChanged, this, &SnapshotComposer::updatePreview);
        else if (auto *box = qobject_cast<QCheckBox *>(field))
            connect(box, &Switch::toggled, this, &SnapshotComposer::updatePreview);
    }

    m_description->setFont(themeFont(QStringLiteral("md")));
    m_description->setFrameShape(QFrame::NoFrame);
    makeFrameless(m_description);
    m_description->viewport()->setAutoFillBackground(false);
    m_description->setPlaceholderText(core::L(QStringLiteral("composer.descriptionPlaceholder")));
    m_description->setAccessibleName(core::L(QStringLiteral("composer.descriptionPlaceholder")));
    m_description->setTabChangesFocus(true);
    // Text always wraps to the box, even a word longer than a line, so it never scrolls sideways.
    m_description->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_description->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // A line edit keeps its text 2 px in from its edge; the same margin here lines the two up.
    m_description->document()->setDocumentMargin(2);
    m_description->installEventFilter(this);

    m_addNote->setIconName(QStringLiteral("edit-file"));
    m_addNote->setInkToken(QStringLiteral("color.state.note"));
    m_addNote->setToolTip(core::L(QStringLiteral("composer.addNoteHint")));
    m_note->setFont(themeFont(QStringLiteral("md")));
    m_note->setPlaceholderText(core::L(QStringLiteral("composer.notePlaceholder")));
    m_note->setAccessibleName(core::L(QStringLiteral("composer.noteName")));
    m_note->setClearButtonEnabled(true);
    m_note->installEventFilter(this);
    m_confirmNote->setInkToken(QStringLiteral("color.state.note"));
    m_confirmNote->setToolTip(core::L(QStringLiteral("composer.confirmNoteHint")));
    m_confirmNote->setEnabled(false);
    connect(m_note, &QLineEdit::textChanged, this,
            [this](const QString &text) { m_confirmNote->setEnabled(!text.trimmed().isEmpty()); });
    connect(m_note, &QLineEdit::returnPressed, m_confirmNote, &QPushButton::click);
    auto *noteLayout = new QHBoxLayout(m_noteBox);
    // The card's layout has no spacing, so the box keeps the same step below the buttons as they keep below the description.
    noteLayout->setContentsMargins(0, themeSpace(QStringLiteral("sm")), 0, 0);
    noteLayout->setSpacing(themeSpace(QStringLiteral("xs")));
    noteLayout->addWidget(m_note, 1);
    noteLayout->addWidget(m_confirmNote, 0, Qt::AlignVCenter);
    m_noteBox->hide();
    // The box glides open and shut rather than snapping the card's height.
    m_noteGlide = new QVariantAnimation(this);
    connect(m_noteGlide, &QVariantAnimation::valueChanged, this,
            [this](const QVariant &value) {
                m_noteBox->setMaximumHeight(value.toInt());
                settleLayouts();
            });
    connect(m_noteGlide, &QVariantAnimation::finished, this, [this] {
        if (m_noteOpen)
            m_noteBox->setMaximumHeight(QWIDGETSIZE_MAX);
        else
            m_noteBox->hide();
    });
    // While the box is open the same button stays, greyed, and throws the note away.
    connect(m_addNote, &QPushButton::clicked, this, [this] {
        if (m_noteOpen)
            discardNote();
        else
            openNote();
    });
    connect(m_confirmNote, &QPushButton::clicked, this, &SnapshotComposer::closeNote);

    m_hint->setFont(themeFont(QStringLiteral("sm")));
    m_hint->setForegroundRole(QPalette::PlaceholderText);
    m_hint->setWordWrap(true);

    // The main part saves (and syncs, when that was chosen); the menu part holds the other ways.
    m_save->setIconName(QStringLiteral("save"));
    m_save->setToolTip(core::L(QStringLiteral("composer.saveTickedFilesSnapshotShortcut"),
                               {{QStringLiteral("shortcut"),
                                 QKeySequence(Qt::CTRL | Qt::Key_Return).toString(QKeySequence::NativeText)}}));
    auto *modes = new QActionGroup(this);
    m_saveOnly = m_save->menu()->addAction(core::L(QStringLiteral("composer.saveOnly")));
    m_saveSync = m_save->menu()->addAction(core::L(QStringLiteral("composer.saveAndSync")));
    for (QAction *mode : {m_saveOnly, m_saveSync}) {
        mode->setCheckable(true);
        modes->addAction(mode);
    }
    m_saveOnly->setChecked(true);
    m_tags = new PillButton(core::L(QStringLiteral("tagPicker.button")), PillButton::Variant::Secondary, this);
    m_tags->setIconName(QStringLiteral("tag"));
    m_tags->setInkToken(QStringLiteral("color.accent.base"));
    m_tags->setToolTip(core::L(QStringLiteral("tagPicker.buttonHint")));
    markTourAnchor(m_tags, QStringLiteral("composer.tags"));
    connect(m_tags, &QPushButton::clicked, this, [this] {
        const QList<core::TagDefinition> definitions = m_tagDefinitions ? m_tagDefinitions() : QList<core::TagDefinition>();
        // Nothing is saved here, so every tick shows on the button at once.
        const auto choose = [this](const QStringList &ids) {
            m_chosenTags = ids;
            showChosenTags();
        };
        TagPicker::open(m_tags, QRect(m_tags->mapToGlobal(QPoint(0, 0)), m_tags->size()), definitions, m_chosenTags, choose,
                        [this](const QList<core::TagDefinition> &list) {
                            if (m_tagsEdited)
                                m_tagsEdited(list);
                        },
                        choose);
    });
    m_putAside = new PillButton(core::L(QStringLiteral("composer.putAside")), PillButton::Variant::Secondary, this);
    markTourAnchor(m_putAside, QStringLiteral("changes.putAside"));
    m_putAside->setIconName(QStringLiteral("put-aside"));
    m_putAside->setInkToken(QStringLiteral("color.action.putAside"));
    m_putAside->setToolTip(Shortcuts::tip(core::L(QStringLiteral("composer.moveAllChangesOutWayNow")), QStringLiteral("putAside")));
    connect(m_putAside, &QPushButton::clicked, this, &SnapshotComposer::putAsideRequested);
    connect(modes, &QActionGroup::triggered, this, [this] {
        updateButton();
        emit saveAndSyncChanged(saveAndSync());
    });

    connect(m_title, &QLineEdit::textChanged, this, [this] {
        updateButton();
        if (!m_restoringDraft)
            emit draftChanged();
    });
    // The wrapped text's height also changes with the box's width, not only with typing.
    connect(m_description->document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, this,
            [this] { fitDescription(); });
    connect(m_description, &QPlainTextEdit::textChanged, this, [this] {
        fitDescription();
        updateButton();
        if (!m_restoringDraft)
            emit draftChanged();
    });
    connect(m_save, &QPushButton::clicked, this, [this] {
        if (m_save->isEnabled())
            emit saveRequested(message(), saveAndSync());
    });
    // The card outlines itself while you write in it, like a text field does.
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *now) {
        const bool inside = now && isAncestorOf(now);
        if (inside != m_focused) {
            m_focused = inside;
            update();
        }
        if (now)
            foldEmptyNote(now);
    });
    connect(&Theme::instance(), &Theme::changed, this, QOverload<>::of(&QWidget::update));

    m_actionBar = new QWidget(this);
    m_actions = new FlowLayout(m_actionBar, themeSpace(QStringLiteral("sm")));
    m_actions->setContentsMargins(0, 0, 0, 0);
    m_actions->addWidget(m_tags);
    m_actions->addWidget(m_addNote);
    m_actions->addWidget(m_putAside);
    m_actionRow = new QBoxLayout(QBoxLayout::LeftToRight);
    m_actionRow->setSpacing(themeSpace(QStringLiteral("sm")));
    m_actionRow->addWidget(m_actionBar, 1);
    m_actionRow->addWidget(m_save, 0, Qt::AlignRight | Qt::AlignTop);

    // Roomier at the sides than top and bottom, like a card's text; the title, the rule under it
    // and the description share one left edge, and the button row sits a clear step below.
    const int side = themeSpace(QStringLiteral("lg"));
    const int end = themeSpace(QStringLiteral("md"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(side, end, side, gripBand()); // the bottom holds the resize grip
    layout->setSpacing(0);
    auto *titleRow = new QHBoxLayout;
    titleRow->setSpacing(themeSpace(QStringLiteral("sm")));
    titleRow->addWidget(m_tag, 0, Qt::AlignVCenter);
    titleRow->addWidget(m_title, 1);
    auto *extrasRow = new QHBoxLayout;
    extrasRow->setSpacing(themeSpace(QStringLiteral("sm")));
    extrasRow->addWidget(m_scope, 1);
    extrasRow->addWidget(m_breaking);
    layout->addLayout(titleRow);
    layout->addLayout(extrasRow);
    layout->addWidget(m_preview);
    layout->addSpacing(themeSpace(QStringLiteral("sm"))); // the rule is drawn in the middle of this
    layout->addWidget(m_description);
    layout->addSpacing(themeSpace(QStringLiteral("sm")));
    layout->addLayout(m_actionRow);
    layout->addWidget(m_hint);
    layout->addWidget(m_noteBox);

    fitDescription();
    setMouseTracking(true); // the bottom edge shows a resize pointer
    setFileCounts(0, 0);
}

void SnapshotComposer::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    CardStyle style;
    style.fillToken = QStringLiteral("color.bg.raised");
    style.outlined = true;
    paintCard(painter, rect(), style);
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal well = themeRadius(QStringLiteral("sm"));
    const int pad = themeSpace(QStringLiteral("xs"));
    painter.setPen(QPen(themeColor(QStringLiteral("color.line.subtle")), 1.0));
    painter.setBrush(themeColor(QStringLiteral("color.bg.base")));
    for (const QWidget *field : {static_cast<const QWidget *>(m_title), static_cast<const QWidget *>(m_description)}) {
        if (field->isVisible())
            painter.drawRoundedRect(QRectF(field->geometry().adjusted(-pad, -pad, pad, pad)).adjusted(0.5, 0.5, -0.5, -0.5), well, well);
    }
    if (m_focused) {
        // A thin outline in the selection colour while writing, not a glow.
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(themeColor(QStringLiteral("color.line.selected")), 1.0));
        painter.setBrush(Qt::NoBrush);
        const qreal radius = themeRadius(QStringLiteral("md"));
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
    }
    {
        // Three short bars of one length in the middle of the bottom band show it can be dragged;
        // quiet at rest, in the selection colour while hovered or dragged.
        const bool active = m_overEdge || m_dragFromY >= 0;
        const qreal bar = std::max(2, themeSpace(QStringLiteral("xs")) / 2);
        const qreal length = themeSpace(QStringLiteral("xl"));
        const qreal top = height() - gripBand() / 2.0 - bar * 2.5;
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(themeColor(active ? QStringLiteral("color.line.selected") : QStringLiteral("color.line.subtle")));
        for (int i = 0; i < 3; ++i)
            painter.drawRoundedRect(QRectF(width() / 2.0 - length / 2, top + i * bar * 2, length, bar), bar / 2, bar / 2);
    }
}

void SnapshotComposer::fitDescription()
{
    const int line = m_description->fontMetrics().lineSpacing();
    // Measured here rather than read from the document, whose line count lags behind a new width.
    const int margin = int(m_description->document()->documentMargin());
    const int width = std::max(1, m_description->viewport()->width() - 2 * margin);
    const QRect wrapped = m_description->fontMetrics().boundingRect(
        QRect(0, 0, width, std::numeric_limits<int>::max() / 2), Qt::TextWordWrap | Qt::TextWrapAnywhere,
        m_description->toPlainText());
    const int text = std::max(1, (wrapped.height() + line - 1) / line) * line + 4;
    // At rest the box is the height the person dragged it to, or 7 lines; longer text grows it up to
    // half the window, so a box dragged taller than that stays as it is.
    const int shortWindowRest = std::max(kDescriptionDragMinLines * line + 4, int(window()->height() * kDescriptionRestMostOfView));
    const int rest = m_chosenHeight > 0 ? clampChosenHeight(m_chosenHeight) : std::min(kDescriptionMinLines * line + 4, shortWindowRest);
    const int wanted = std::max(rest, std::min(text, int(window()->height() * kDescriptionMostOfView)));
    // Only text taller than the box scrolls; the box's own line count can lag behind and show a bar.
    m_description->setVerticalScrollBarPolicy(wanted < text ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    if (wanted == m_descriptionHeight)
        return;
    // The box grows (or shrinks) a line at a time with a short glide, so the files above it
    // don't jump.
    const int ms = isVisible() && m_descriptionHeight > 0 && m_dragFromY < 0 ? Motion::duration(QStringLiteral("fast")) : 0;
    const int from = m_descriptionHeight > 0 ? m_descriptionHeight : wanted;
    m_descriptionHeight = wanted;
    if (ms <= 0) {
        m_description->setFixedHeight(wanted);
        return;
    }
    auto *grow = new QVariantAnimation(this);
    grow->setDuration(ms);
    grow->setStartValue(from);
    grow->setEndValue(wanted);
    grow->setEasingCurve(QEasingCurve::OutCubic);
    connect(grow, &QVariantAnimation::valueChanged, m_description,
            [this](const QVariant &value) { m_description->setFixedHeight(value.toInt()); });
    grow->start(QAbstractAnimation::DeleteWhenStopped);
}

void SnapshotComposer::setFileCounts(int chosen, int total)
{
    m_chosen = chosen;
    m_total = total;
    updateButton();
}

void SnapshotComposer::fillTags()
{
    const QString chosen = m_tag->currentData().toString();
    const QSignalBlocker block(m_tag);
    m_tag->clear();
    m_tag->addItem(core::L(QStringLiteral("composer.noTag")), QString());
    const int dot = QFontMetrics(m_tag->font()).height() / 2;
    for (const core::SnapshotTag &tag : core::SnapshotTags::all()) {
        QPixmap swatch(dot * 2, dot * 2);
        swatch.fill(Qt::transparent);
        QPainter painter(&swatch);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(TagLook::color(tag));
        painter.drawEllipse(QRectF(dot / 2.0, dot / 2.0, dot, dot));
        painter.end();
        m_tag->addItem(QIcon(swatch), TagLook::name(tag), tag.id);
        m_tag->setItemData(m_tag->count() - 1, TagLook::hint(tag), Qt::ToolTipRole);
        m_tag->setItemData(m_tag->count() - 1, TagLook::color(tag), ChipComboBox::ColorRole);
    }
    m_tag->setCurrentIndex(std::max(0, m_tag->findData(chosen)));
}

void SnapshotComposer::setAdvanced(bool advanced)
{
    m_advanced = advanced;
    updateTagExtras();
}

void SnapshotComposer::updateTagExtras()
{
    const bool shown = m_advanced && !m_tag->currentData().toString().isEmpty();
    m_scope->setVisible(shown);
    m_breaking->setVisible(shown);
    updatePreview();
}

void SnapshotComposer::updatePreview()
{
    const QString firstLine = message().section(QLatin1Char('\n'), 0, 0);
    const bool shown = m_advanced && !m_tag->currentData().toString().isEmpty() && !firstLine.isEmpty();
    m_preview->setText(firstLine);
    m_preview->setVisible(shown);
}

void SnapshotComposer::setTagSource(std::function<QList<core::TagDefinition>()> definitions,
                                    std::function<void(const QList<core::TagDefinition> &)> edited)
{
    m_tagDefinitions = std::move(definitions);
    m_tagsEdited = std::move(edited);
}

void SnapshotComposer::clearChosenTags()
{
    m_chosenTags.clear();
    showChosenTags();
}

void SnapshotComposer::showChosenTags()
{
    setTourValue(m_tags, m_chosenTags.join(QLatin1Char(',')));
    QStringList names;
    const QList<core::TagDefinition> definitions = m_tagDefinitions ? m_tagDefinitions() : QList<core::TagDefinition>();
    for (const QString &id : std::as_const(m_chosenTags)) {
        for (const core::TagDefinition &tag : definitions) {
            if (tag.id == id)
                names.append(tag.name);
        }
    }
    m_tags->setText(names.isEmpty() ? core::L(QStringLiteral("tagPicker.button")) : names.join(QStringLiteral(", ")));
    fitActions();
}

void SnapshotComposer::refreshTags()
{
    fillTags();
}

void SnapshotComposer::setSaving(bool saving)
{
    m_saving = saving;
    m_tag->setEnabled(!saving);
    m_scope->setReadOnly(saving);
    m_breaking->setEnabled(!saving);
    m_title->setReadOnly(saving);
    m_description->setReadOnly(saving);
    updateButton();
}

void SnapshotComposer::setSaveAndSync(bool on)
{
    (on ? m_saveSync : m_saveOnly)->setChecked(true);
    updateButton();
}

bool SnapshotComposer::saveAndSync() const
{
    return m_saveSync->isChecked();
}

core::Draft SnapshotComposer::draft() const
{
    core::Draft draft;
    draft.title = m_title->text();
    draft.description = m_description->toPlainText();
    draft.tag = m_tag->currentData().toString();
    draft.scope = m_scope->text();
    draft.breaking = m_breaking->isChecked();
    return draft;
}

void SnapshotComposer::setDraft(const core::Draft &draft)
{
    m_restoringDraft = true;
    m_title->setText(draft.title);
    m_description->setPlainText(draft.description);
    m_tag->setCurrentIndex(std::max(0, m_tag->findData(draft.tag)));
    m_scope->setText(draft.scope);
    m_breaking->setChecked(draft.breaking);
    m_restoringDraft = false;
}

void SnapshotComposer::clearMessage()
{
    m_title->clear();
    m_description->clear();
    m_tag->setCurrentIndex(0);
    m_scope->clear();
    m_breaking->setChecked(false);
    m_note->clear();
    m_fileRefs->clear();
    closeNote();
}

QString SnapshotComposer::note() const
{
    return m_noteOpen || m_noteAdded ? m_fileRefs->storedText() : QString();
}

void SnapshotComposer::openNote()
{
    m_noteOpen = true;
    glideNote();
    fitActions();
    m_note->setFocus();
    qApp->installEventFilter(this); // a click anywhere else folds the box while it is empty
}

void SnapshotComposer::closeNote()
{
    const bool added = !m_note->text().trimmed().isEmpty();
    if (!added)
        m_note->clear();
    m_noteAdded = added;
    qApp->removeEventFilter(this);
    const bool hadFocus = m_noteBox->isAncestorOf(QApplication::focusWidget());
    m_noteOpen = false;
    glideNote();
    fitActions();
    if (hadFocus)
        m_addNote->setFocus();
}

void SnapshotComposer::settleLayouts()
{
    // A new height normally reaches each enclosing layout one event-loop pass after the last, so
    // the card's edge trails its contents by a frame or two; laying them all out now keeps them together.
    for (QWidget *widget = this; widget; widget = widget->parentWidget()) {
        if (QLayout *layout = widget->layout())
            layout->activate();
        if (widget->isWindow())
            break;
    }
}

void SnapshotComposer::glideNote()
{
    m_noteGlide->stop();
    const int duration = Motion::duration(QStringLiteral("slow"));
    if (duration <= 0 || !isVisible()) {
        m_noteBox->setMaximumHeight(QWIDGETSIZE_MAX);
        m_noteBox->setVisible(m_noteOpen);
        return;
    }
    // The field and its button keep their height while the box is cut short, so they slide, not squash.
    for (QWidget *part : {static_cast<QWidget *>(m_note), static_cast<QWidget *>(m_confirmNote)})
        part->setFixedHeight(part->sizeHint().height());
    const int full = m_noteBox->sizeHint().height();
    const int from = m_noteBox->isVisible() ? std::min(m_noteBox->height(), full) : 0;
    m_noteBox->setMaximumHeight(from);
    m_noteBox->show();
    m_noteGlide->setDuration(duration);
    // Eased at both ends: an ease-out puts most of the move in the first frame or two, which reads as a snap.
    m_noteGlide->setEasingCurve(QEasingCurve::InOutCubic);
    m_noteGlide->setStartValue(from);
    m_noteGlide->setEndValue(m_noteOpen ? full : 0);
    m_noteGlide->start();
}

void SnapshotComposer::discardNote()
{
    m_note->clear();
    closeNote();
}

QStringList SnapshotComposer::noteMentions() const
{
    return note().isEmpty() ? QStringList() : m_mentions->mentions();
}

void SnapshotComposer::setPeople(const QList<core::NotePerson> &people)
{
    m_mentions->setPeople(people);
}

QString SnapshotComposer::title() const
{
    return m_title->text().trimmed();
}

QString SnapshotComposer::description() const
{
    return m_description->toPlainText().trimmed();
}

QString SnapshotComposer::message() const
{
    core::TaggedTitle tagged;
    tagged.tag = m_tag->currentData().toString();
    tagged.title = title();
    if (m_advanced) {
        tagged.scope = m_scope->text();
        tagged.breaking = m_breaking->isChecked();
    }
    return core::SnapshotTags::compose(tagged, description());
}

void SnapshotComposer::foldEmptyNote(QWidget *target)
{
    // The greyed Add note button is left out: its own click closes the box.
    if (m_noteOpen && m_note->text().trimmed().isEmpty() && target != m_addNote
        && target != m_noteBox && !m_noteBox->isAncestorOf(target))
        closeNote();
}

bool SnapshotComposer::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonPress && watched->isWidgetType())
        foldEmptyNote(static_cast<QWidget *>(watched));
    if (watched == window() && event->type() == QEvent::Resize)
        fitDescription();
    // A new width rewraps the text only after the box handled its resize, so measure after that.
    if (watched == m_description && event->type() == QEvent::Resize
        && static_cast<QResizeEvent *>(event)->size().width() != static_cast<QResizeEvent *>(event)->oldSize().width())
        QMetaObject::invokeMethod(this, &SnapshotComposer::fitDescription, Qt::QueuedConnection);
    if (watched == m_note && event->type() == QEvent::KeyPress
        && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
        closeNote();
        return true;
    }
    if ((watched == m_title || watched == m_description) && event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
        if (enter && key->modifiers().testFlag(Qt::ControlModifier)) {
            m_save->click();
            return true;
        }
        // Enter in the title moves on rather than saving: the description is right there, and
        // saving from a one-line box by accident is how half-written titles get committed.
        if (enter && watched == m_title && key->modifiers() == Qt::NoModifier) {
            m_description->setFocus();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void SnapshotComposer::updateButton()
{
    // The description is optional; only the title decides whether there is something to save.
    const bool ready = !m_saving && m_chosen > 0 && !title().isEmpty();
    m_save->setEnabled(ready);
    m_putAside->setEnabled(!m_saving && m_total > 0);

    if (m_saving) {
        m_save->setText(core::Ln(QStringLiteral("composer.savingCount"), m_chosen));
    } else {
        const QString count = core::Ln(QStringLiteral("composer.saveCount"), m_chosen, {{QStringLiteral("count"), m_chosen}});
        m_save->setText(saveAndSync() ? core::Ln(QStringLiteral("composer.saveSyncCount"), m_chosen, {{QStringLiteral("count"), m_chosen}})
                                      : count);
    }
    m_save->updateGeometry();
    fitActions();

    // The line under the button says how to save, or that no file is ticked; a missing title shows
    // only as the greyed Save (owner 2026-10-01).
    const bool noFiles = m_chosen == 0 && m_total > 0;
    if (noFiles)
        m_hint->setText(core::L(QStringLiteral("composer.needFiles")));
    else
        m_hint->setText(core::L(QStringLiteral("composer.hint"),
                                {{QStringLiteral("shortcut"), QKeySequence(Qt::CTRL | Qt::Key_Return).toString(QKeySequence::NativeText)}}));
    m_hint->setVisible(noFiles || (ready && width() > Theme::instance().size(QStringLiteral("pane.inspectorMin"), 300)));
}

void SnapshotComposer::setFileSource(std::function<QStringList()> firstFiles, std::function<QStringList()> allFiles)
{
    m_fileRefs->setSource(std::move(firstFiles), std::move(allFiles));
}

void SnapshotComposer::addAction(QWidget *action)
{
    action->setParent(m_actionBar);
    m_actions->addWidget(action);
    fitActions();
}

void SnapshotComposer::fitActions()
{
    // Open: greyed, and a click throws the note away. Closed: "Edit note" once one was added.
    const bool open = m_noteOpen;
    const QString noteText = core::L(m_noteAdded && !open ? QStringLiteral("composer.editNote") : QStringLiteral("composer.leaveNote"));
    if (m_addNote->text() != noteText)
        m_addNote->setText(noteText);
    m_addNote->setInkToken(open ? QStringLiteral("color.text.muted") : QStringLiteral("color.state.note"));
    m_addNote->setToolTip(core::L(open         ? QStringLiteral("composer.discardNoteHint")
                                  : m_noteAdded ? QStringLiteral("composer.editNoteHint")
                                                : QStringLiteral("composer.addNoteHint")));
    const int whole = std::max(1, width() - 2 * themeSpace(QStringLiteral("lg")));
    const int beside = std::max(1, whole - m_save->sizeHint().width() - m_actionRow->spacing());
    const int oneLine = m_save->sizeHint().height();
    const bool stacked = m_actions->heightForWidth(beside) > 2 * oneLine + themeSpace(QStringLiteral("sm"));
    m_actionRow->setDirection(stacked ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    m_actionBar->setFixedHeight(m_actions->heightForWidth(stacked ? whole : beside));
}

void SnapshotComposer::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    fitActions();
}

void SnapshotComposer::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    // The window can change when a tab is torn off; its height limits the description.
    window()->installEventFilter(this);
    fitDescription();
}

void SnapshotComposer::setChosenDescriptionHeight(int height)
{
    m_chosenHeight = std::max(0, height);
    fitDescription();
}

int SnapshotComposer::clampChosenHeight(int height) const
{
    const int smallest = kDescriptionDragMinLines * m_description->fontMetrics().lineSpacing() + 4;
    return std::clamp(height, smallest, std::max(smallest, int(window()->height() * kDescriptionDragMostOfView)));
}

bool SnapshotComposer::onResizeEdge(const QPoint &point) const
{
    // Only around the grip itself, so it lights up when the pointer is on it, not anywhere along the edge.
    const int reach = themeSpace(QStringLiteral("xl")) / 2 + themeSpace(QStringLiteral("md"));
    return point.y() >= height() - gripBand() && point.y() <= height() && std::abs(point.x() - width() / 2) <= reach;
}

void SnapshotComposer::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && onResizeEdge(event->position().toPoint())) {
        m_dragFromY = int(event->globalPosition().y());
        m_dragFromHeight = m_chosenHeight > 0 ? clampChosenHeight(m_chosenHeight) : m_description->height();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void SnapshotComposer::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragFromY >= 0) {
        m_chosenHeight = clampChosenHeight(m_dragFromHeight + int(event->globalPosition().y()) - m_dragFromY);
        fitDescription();
        return;
    }
    const bool over = onResizeEdge(event->position().toPoint());
    if (over != m_overEdge) {
        m_overEdge = over;
        if (over) {
            setCursor(Qt::SizeVerCursor);
            QToolTip::showText(event->globalPosition().toPoint(), core::L(QStringLiteral("composer.resizeHint")), this);
        } else {
            unsetCursor();
            QToolTip::hideText();
        }
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void SnapshotComposer::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_dragFromY >= 0 && event->button() == Qt::LeftButton) {
        m_dragFromY = -1;
        emit chosenDescriptionHeightChanged(m_chosenHeight);
        update();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void SnapshotComposer::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && onResizeEdge(event->position().toPoint())) {
        m_dragFromY = -1;
        m_chosenHeight = 0;
        fitDescription();
        emit chosenDescriptionHeightChanged(0);
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void SnapshotComposer::leaveEvent(QEvent *event)
{
    QWidget::leaveEvent(event);
    if (m_overEdge && m_dragFromY < 0) {
        m_overEdge = false;
        unsetCursor();
        update();
    }
}

void SnapshotComposer::focusTitle()
{
    m_title->setFocus(Qt::ShortcutFocusReason);
}

} // namespace gitease::ui
