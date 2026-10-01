#include "ui/shell/Shortcuts.h"
#include "ui/widgets/SnapshotComposer.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/FileRefCompleter.h"
#include "ui/components/MentionCompleter.h"
#include "ui/components/Paint.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"

#include <QActionGroup>
#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QTextDocument>
#include <QVariantAnimation>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

// The description is two lines tall at rest and grows to six before it scrolls (docs/ui/05 §1a).
constexpr int kDescriptionMinLines = 2;
constexpr int kDescriptionMaxLines = 6;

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
    , m_title(new QLineEdit(this))
    , m_description(new QPlainTextEdit(this))
    , m_hint(new QLabel(this))
    , m_addNote(new PillButton(core::L(QStringLiteral("composer.leaveNote")), PillButton::Variant::Secondary, this))
    , m_noteBox(new QWidget(this))
    , m_note(new QLineEdit(m_noteBox))
    , m_mentions(new MentionCompleter(m_note))
    , m_fileRefs(new FileRefCompleter(m_note))
    , m_save(new SplitButton(core::L(QStringLiteral("composer.saveSnapshot")), core::L(QStringLiteral("composer.menuName")), this))
{
    QFont titleFont = themeFont(QStringLiteral("lg"));
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    m_title->setFrame(false);
    makeFrameless(m_title);
    m_title->setPlaceholderText(core::L(QStringLiteral("composer.titlePlaceholder")));
    m_title->setAccessibleName(core::L(QStringLiteral("composer.titlePlaceholder")));
    m_title->installEventFilter(this);

    m_description->setFont(themeFont(QStringLiteral("md")));
    m_description->setFrameShape(QFrame::NoFrame);
    makeFrameless(m_description);
    m_description->viewport()->setAutoFillBackground(false);
    m_description->setPlaceholderText(core::L(QStringLiteral("composer.descriptionPlaceholder")));
    m_description->setAccessibleName(core::L(QStringLiteral("composer.descriptionPlaceholder")));
    m_description->setTabChangesFocus(true);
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
    auto *closeNote = new IconButton(QStringLiteral("close"), core::L(QStringLiteral("composer.closeNote")), m_noteBox);
    auto *noteLayout = new QHBoxLayout(m_noteBox);
    noteLayout->setContentsMargins(0, 0, 0, 0);
    noteLayout->setSpacing(themeSpace(QStringLiteral("xs")));
    noteLayout->addWidget(m_note, 1);
    noteLayout->addWidget(closeNote, 0, Qt::AlignVCenter);
    m_noteBox->hide();
    connect(m_addNote, &QPushButton::clicked, this, &SnapshotComposer::openNote);
    connect(closeNote, &QToolButton::clicked, this, &SnapshotComposer::closeNote);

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
    m_putAside = new PillButton(core::L(QStringLiteral("composer.putAside")), PillButton::Variant::Secondary, this);
    m_putAside->setIconName(QStringLiteral("put-aside"));
    m_putAside->setInkToken(QStringLiteral("color.action.putAside"));
    m_wordy.append({m_putAside, m_putAside->text()});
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
    });
    connect(&Theme::instance(), &Theme::changed, this, QOverload<>::of(&QWidget::update));

    m_actions = new QHBoxLayout;
    m_actions->setSpacing(themeSpace(QStringLiteral("sm")));
    m_actions->addWidget(m_save, 0, Qt::AlignVCenter);
    m_actions->addWidget(m_addNote, 0, Qt::AlignVCenter);
    m_actions->addWidget(m_putAside, 0, Qt::AlignVCenter);
    m_actions->addStretch(1);

    // Roomier at the sides than top and bottom, like a card's text; the title, the rule under it
    // and the description share one left edge, and the button row sits a clear step below.
    const int side = themeSpace(QStringLiteral("lg"));
    const int end = themeSpace(QStringLiteral("md"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(side, end, side, end);
    layout->setSpacing(0);
    layout->addWidget(m_title);
    layout->addSpacing(themeSpace(QStringLiteral("sm"))); // the rule is drawn in the middle of this
    layout->addWidget(m_description);
    layout->addSpacing(themeSpace(QStringLiteral("sm")));
    layout->addLayout(m_actions);
    layout->addWidget(m_hint);
    layout->addWidget(m_noteBox);

    fitDescription();
    setFileCounts(0, 0);
}

void SnapshotComposer::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    CardStyle style;
    style.fillToken = QStringLiteral("color.bg.raised");
    style.selected = false;
    paintCard(painter, rect(), style);
    // A hairline under the title, so the two fields read as a heading and its text rather than
    // as two loose lines of type.
    const int inset = themeSpace(QStringLiteral("lg"));
    const qreal ruleY = (m_title->geometry().bottom() + m_description->geometry().top()) / 2.0 + 0.5;
    painter.setPen(QPen(themeColor(QStringLiteral("color.line.subtle")), 1.0));
    painter.drawLine(QPointF(inset, ruleY), QPointF(width() - inset, ruleY));
    if (m_focused) {
        // A thin outline in the selection colour while writing, not a glow.
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(themeColor(QStringLiteral("color.line.selected")), 1.0));
        painter.setBrush(Qt::NoBrush);
        const qreal radius = themeRadius(QStringLiteral("md"));
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
    }
}

void SnapshotComposer::fitDescription()
{
    const int line = m_description->fontMetrics().lineSpacing();
    const int lines = std::clamp(int(m_description->document()->size().height()), kDescriptionMinLines, kDescriptionMaxLines);
    const int wanted = lines * line + 4;
    if (wanted == m_descriptionHeight)
        return;
    // The box grows (or shrinks) a line at a time with a short glide, so the files above it
    // don't jump.
    const int ms = isVisible() && m_descriptionHeight > 0 ? Motion::duration(QStringLiteral("fast")) : 0;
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

void SnapshotComposer::setSaving(bool saving)
{
    m_saving = saving;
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
    return {m_title->text(), m_description->toPlainText()};
}

void SnapshotComposer::setDraft(const core::Draft &draft)
{
    m_restoringDraft = true;
    m_title->setText(draft.title);
    m_description->setPlainText(draft.description);
    m_restoringDraft = false;
}

void SnapshotComposer::clearMessage()
{
    m_title->clear();
    m_description->clear();
    m_note->clear();
    m_fileRefs->clear();
    closeNote();
}

QString SnapshotComposer::note() const
{
    return m_noteBox->isVisibleTo(this) ? m_fileRefs->storedText() : QString();
}

void SnapshotComposer::openNote()
{
    m_addNote->hide();
    m_noteBox->show();
    m_note->setFocus();
}

void SnapshotComposer::closeNote()
{
    const bool draft = !m_note->text().trimmed().isEmpty();
    if (!draft)
        m_note->clear();
    m_noteDraft = draft;
    fitActions();
    const bool hadFocus = m_noteBox->isAncestorOf(QApplication::focusWidget());
    m_noteBox->hide();
    m_addNote->show();
    if (hadFocus)
        m_addNote->setFocus();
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
    const QString heading = title();
    if (heading.isEmpty())
        return {};
    const QString rest = description();
    // A blank line between them is how Git itself tells a subject from a body, which is what lets
    // History and the graph show the title on its own.
    return rest.isEmpty() ? heading : heading + QStringLiteral("\n\n") + rest;
}

bool SnapshotComposer::eventFilter(QObject *watched, QEvent *event)
{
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
    m_actions->insertWidget(m_actions->count() - 1, action, 0, Qt::AlignVCenter);
    if (auto *pill = qobject_cast<PillButton *>(action))
        m_wordy.append({pill, pill->text()});
    fitActions();
}

void SnapshotComposer::fitActions()
{
    const int room = width() - 2 * themeSpace(QStringLiteral("lg"));
    const QString noteText = core::L(m_noteDraft ? QStringLiteral("composer.editNoteDraft") : QStringLiteral("composer.leaveNote"));
    const auto wordyWidth = [this](const PillButton *button, const QString &text) {
        return button->fontMetrics().horizontalAdvance(text) + 2 * themeSpace(QStringLiteral("xl")) + m_actions->spacing();
    };
    int needed = m_save->sizeHint().width() + wordyWidth(m_addNote, noteText);
    for (const Wordy &wordy : std::as_const(m_wordy))
        needed += wordyWidth(wordy.button, wordy.text);
    const bool compact = needed > room;
    for (const Wordy &wordy : std::as_const(m_wordy)) {
        const QString text = compact ? QString() : wordy.text;
        if (wordy.button->text() != text)
            wordy.button->setText(text);
    }
    const QString shownNote = compact ? QString() : noteText;
    if (m_addNote->text() != shownNote)
        m_addNote->setText(shownNote);
    m_addNote->setToolTip(core::L(m_noteDraft ? QStringLiteral("composer.editNoteDraft") : QStringLiteral("composer.addNoteHint")));
}

void SnapshotComposer::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    fitActions();
}

void SnapshotComposer::focusTitle()
{
    m_title->setFocus(Qt::ShortcutFocusReason);
}

} // namespace gitease::ui
