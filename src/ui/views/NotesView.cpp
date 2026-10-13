#include "ui/views/NotesView.h"
#include "ui/components/FileRefCompleter.h"
#include "ui/components/NoteLinks.h"

#include "core/i18n/Localization.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "ui/OperationFeedback.h"
#include "core/service/RepositoryState.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/components/MentionCompleter.h"
#include "core/model/Identity.h"
#include "ui/components/Labels.h"
#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/NoteCard.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QMenu>
#include <QAbstractListModel>
#include <QCheckBox>
#include <QComboBox>
#include <QMessageBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QListView>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <numeric>

namespace gitease::ui {

/// The Notes view's rows: a heading per snapshot, then its notes.
class NotesListModel final : public QAbstractListModel {
public:
    using QAbstractListModel::QAbstractListModel;

    /// One row: the group it belongs to, and which of its notes (-1 for the heading).
    struct Row {
        int group = -1;
        int note = -1;
    };

    void setGroups(const QList<NoteGroup> &groups, std::function<QString(const QString &)> emailFor)
    {
        beginResetModel();
        m_groups = groups;
        m_emailFor = std::move(emailFor);
        m_rows.clear();
        for (int g = 0; g < m_groups.size(); ++g) {
            m_rows.append({g, -1});
            for (int n = 0; n < m_groups.at(g).notes.size(); ++n)
                m_rows.append({g, n});
        }
        endResetModel();
    }

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }

    QVariant data(const QModelIndex &index, int role) const override
    {
        const NoteGroup *group = groupAt(index.row());
        if (!group || (role != Qt::AccessibleTextRole && role != Qt::ToolTipRole))
            return {};
        const core::Note *note = noteAt(index.row());
        if (!note)
            return group->snapshot.subject;
        return core::L(QStringLiteral("rail.note.accessible"),
                       {{QStringLiteral("author"), note->author},
                        {QStringLiteral("time"), TimelineDelegate::friendlyTime(note->when, QDateTime::currentDateTime())},
                        {QStringLiteral("text"), note->text}});
    }

    const NoteGroup *groupAt(int row) const
    {
        if (row < 0 || row >= m_rows.size())
            return nullptr;
        return &m_groups.at(m_rows.at(row).group);
    }

    const core::Note *noteAt(int row) const
    {
        const NoteGroup *group = groupAt(row);
        const int note = group ? m_rows.at(row).note : -1;
        return note >= 0 ? &group->notes.at(note) : nullptr;
    }

    int rowFor(const QString &snapshotId, int noteIndex) const
    {
        for (int i = 0; i < m_rows.size(); ++i) {
            const Row &row = m_rows.at(i);
            if (m_groups.at(row.group).snapshot.id == snapshotId && row.note == noteIndex)
                return i;
        }
        return -1;
    }

    QString emailFor(const QString &userId) const { return m_emailFor ? m_emailFor(userId) : QString(); }
    bool isEmpty() const { return m_groups.isEmpty(); }
    int noteCount() const { return int(m_rows.size() - m_groups.size()); }

private:
    QList<NoteGroup> m_groups;
    QList<Row> m_rows;
    std::function<QString(const QString &)> m_emailFor;
};

namespace {

/// Paints the Notes view: a snapshot's title as a heading, then its notes as roomy message cards
/// set in from the heading, the way children sit under their parent.
class NotesDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto *model = static_cast<const NotesListModel *>(index.model());
        const int width = rowWidth(option);
        const Theme &theme = Theme::instance();
        if (const core::Note *note = model->noteAt(index.row()))
            return {width, NoteCard::height(*note, width - childIndent(), NoteCard::roomy()) + theme.size(QStringLiteral("rowGap"), 2) * 2};
        QFont title = themeFont(QStringLiteral("lg"));
        title.setBold(true);
        const int top = model->groupAt(index.row()) && index.row() > 0 ? themeSpace(QStringLiteral("lg")) : 0;
        return {width, top + QFontMetrics(title).height() + QFontMetrics(themeFont(QStringLiteral("sm"))).height()
                           + themeSpace(QStringLiteral("sm"))};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto *model = static_cast<const NotesListModel *>(index.model());
        const NoteGroup *group = model->groupAt(index.row());
        if (!group)
            return;
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
        const bool focused = option.state.testFlag(QStyle::State_HasFocus) && option.state.testFlag(QStyle::State_KeyboardFocusChange);
        if (const core::Note *note = model->noteAt(index.row())) {
            const int gap = Theme::instance().size(QStringLiteral("rowGap"), 2);
            const QRect card = option.rect.adjusted(childIndent(), gap, 0, -gap);
            NoteCard::paint(*painter, card, *note, model->emailFor(note->userId), group->accent, NoteCard::roomy(),
                            selected, hovered, focused);
            return;
        }
        paintHeading(painter, option, *group, selected || hovered);
    }

private:
    /// How far notes sit in from their snapshot's heading.
    static int childIndent() { return Theme::instance().size(QStringLiteral("note.indent"), 24); }

    /// The row width to lay out against, the same before and after the scroll bar appears.
    static int rowWidth(const QStyleOptionViewItem &option)
    {
        const auto *view = qobject_cast<const QAbstractItemView *>(option.widget);
        if (!view)
            return option.rect.width();
        const QScrollBar *bar = view->verticalScrollBar();
        return view->viewport()->width()
            - (bar->isVisible() ? 0 : view->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, bar));
    }

    static void paintHeading(QPainter *painter, const QStyleOptionViewItem &option, const NoteGroup &group, bool lit)
    {
        const Theme &theme = Theme::instance();
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        QFont title = themeFont(QStringLiteral("lg"));
        title.setBold(true);
        const QFontMetrics titleMetrics(title);
        const QFont small = themeFont(QStringLiteral("sm"));
        const int top = option.rect.bottom() + 1 - titleMetrics.height() - QFontMetrics(small).height() - themeSpace(QStringLiteral("sm"));
        const int dot = theme.size(QStringLiteral("lane.node"), 9);
        painter->setPen(Qt::NoPen);
        painter->setBrush(group.accent);
        painter->drawEllipse(QPointF(option.rect.left() + dot / 2.0 + 1, top + titleMetrics.height() / 2.0), dot / 2.0, dot / 2.0);
        const int left = option.rect.left() + dot + themeSpace(QStringLiteral("sm"));
        const int width = option.rect.right() - left;
        painter->setFont(title);
        painter->setPen(theme.color(lit ? QStringLiteral("color.accent.base") : QStringLiteral("color.text.primary")));
        painter->drawText(QRect(left, top, width, titleMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
                          titleMetrics.elidedText(group.snapshot.subject, Qt::ElideRight, width));
        painter->setFont(small);
        painter->setPen(theme.color(QStringLiteral("color.text.muted")));
        const QString meta = core::L(QStringLiteral("notes.groupMeta"),
                                     {{QStringLiteral("person"), group.snapshot.authorName},
                                      {QStringLiteral("time"), TimelineDelegate::friendlyTime(group.snapshot.when, QDateTime::currentDateTime())},
                                      {QStringLiteral("count"), group.notes.size()}});
        painter->drawText(QRect(left, top + titleMetrics.height(), width, QFontMetrics(small).height()), Qt::AlignLeft | Qt::AlignVCenter, meta);
        painter->restore();
    }
};

} // namespace

NotesView::NotesView(core::IGitBackend &backend, QWidget *parent)
    : QWidget(parent)
    , m_backend(backend)
    , m_model(new NotesListModel(this))
    , m_stack(new QStackedWidget(this))
    , m_list(new QListView(m_stack))
    , m_empty(new EmptyState(MascotFace::Calm, core::L(QStringLiteral("notes.emptyTitle")),
                             core::L(QStringLiteral("notes.emptyBody")), m_stack))
    , m_count(new QLabel(this))
    , m_target(new QLabel(this))
    , m_text(new QLineEdit(this))
    , m_post(new QPushButton(core::L(QStringLiteral("notes.post")), this))
    , m_showSnapshot(new QPushButton(core::L(QStringLiteral("notes.showSnapshot")), this))
    , m_edit(new QPushButton(core::L(QStringLiteral("notes.edit")), this))
    , m_delete(new QPushButton(core::L(QStringLiteral("notes.delete")), this))
    , m_cancelEdit(new QPushButton(core::L(QStringLiteral("notes.cancelEdit")), this))
    , m_mentions(new MentionCompleter(m_text))
    , m_fileRefs(new FileRefCompleter(m_text))
    , m_search(new SearchField(core::L(QStringLiteral("notes.searchPlaceholder")), this))
    , m_age(new QComboBox(this))
    , m_mentionsMe(new Switch(core::L(QStringLiteral("notes.mentionsMe")), this))
    , m_scopeBar(new QWidget(this))
    , m_scopeTitle(new QLabel(m_scopeBar))
    , m_onlyThis(new QPushButton(core::L(QStringLiteral("notes.onlyThis")), this))
{
    auto *title = new QLabel(core::L(QStringLiteral("notes.viewTitle")), this);
    QFont titleFont = themeFont(QStringLiteral("title"));
    titleFont.setBold(true);
    title->setFont(titleFont);
    m_count->setFont(themeFont(QStringLiteral("sm")));
    m_count->setForegroundRole(QPalette::PlaceholderText);

    m_list->setModel(m_model);
    m_list->setItemDelegate(new NotesDelegate(m_list));
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setResizeMode(QListView::Adjust);
    m_list->setMouseTracking(true);
    m_list->setAttribute(Qt::WA_Hover);
    m_list->viewport()->setAutoFillBackground(false);
    // Right-click on a note: the same Show the snapshot, Edit and Delete as the buttons under the list.
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_list, &QWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        const QModelIndex index = m_list->indexAt(position);
        if (!index.isValid())
            return;
        m_list->setCurrentIndex(index);
        QMenu menu(this);
        for (QPushButton *button : {m_onlyThis, m_showSnapshot, m_edit, m_delete}) {
            if (button->isHidden())
                continue;
            QAction *action = menu.addAction(button->text());
            action->setEnabled(button->isEnabled());
            connect(action, &QAction::triggered, button, &QPushButton::click);
        }
        if (!menu.isEmpty())
            menu.exec(m_list->viewport()->mapToGlobal(position));
    });
    m_list->viewport()->installEventFilter(this);
    m_list->setAccessibleName(core::L(QStringLiteral("notes.viewTitle")));
    connect(m_list->selectionModel(), &QItemSelectionModel::currentChanged, this, &NotesView::updateTarget);
    m_stack->addWidget(m_list);
    m_stack->addWidget(m_empty);

    m_target->setFont(themeFont(QStringLiteral("sm")));
    m_target->setForegroundRole(QPalette::PlaceholderText);
    m_text->setPlaceholderText(core::L(QStringLiteral("notes.placeholder")));
    m_text->setAccessibleName(core::L(QStringLiteral("notes.boxName")));
    m_text->setClearButtonEnabled(true);
    m_post->setIcon(themeIcon(QStringLiteral("edit-file")));
    m_post->setEnabled(false);
    m_showSnapshot->setIcon(themeIcon(QStringLiteral("snapshot")));
    connect(m_text, &QLineEdit::textChanged, this, [this](const QString &text) { m_post->setEnabled(!text.trimmed().isEmpty()); });
    m_edit->setIcon(themeIcon(QStringLiteral("edit-file")));
    m_delete->setIcon(themeIcon(QStringLiteral("discard")));
    m_cancelEdit->hide();
    connect(m_edit, &QPushButton::clicked, this, &NotesView::startEditing);
    connect(m_delete, &QPushButton::clicked, this, &NotesView::deleteChosen);
    connect(m_cancelEdit, &QPushButton::clicked, this, &NotesView::stopEditing);

    m_search->setToolTip(core::L(QStringLiteral("notes.searchHint")));
    connect(m_search, &SearchField::searchChanged, this, &NotesView::applyFilter);
    m_age->addItem(core::L(QStringLiteral("notes.age.any")), 0);
    m_age->addItem(core::L(QStringLiteral("notes.age.week")), 7);
    m_age->addItem(core::L(QStringLiteral("notes.age.month")), 30);
    m_age->setAccessibleName(core::L(QStringLiteral("notes.age.name")));
    m_age->setToolTip(core::L(QStringLiteral("notes.age.name")));
    connect(m_age, &QComboBox::currentIndexChanged, this, &NotesView::applyFilter);
    m_mentionsMe->setToolTip(core::L(QStringLiteral("notes.mentionsMeHint")));
    connect(m_mentionsMe, &Switch::toggled, this, &NotesView::applyFilter);
    connect(backend.state(), &core::RepositoryState::opened, this, &NotesView::readWhoIAm);
    readWhoIAm();
    connect(m_text, &QLineEdit::returnPressed, this, &NotesView::postNote);
    connect(m_post, &QPushButton::clicked, this, &NotesView::postNote);
    connect(m_showSnapshot, &QPushButton::clicked, this, [this] {
        if (const NoteGroup *group = m_model->groupAt(m_list->currentIndex().row()))
            emit snapshotRequested(group->snapshot);
    });

    // One snapshot's notes on their own: which one, and the way back to all of them.
    m_onlyThis->setIcon(themeIcon(QStringLiteral("snapshot")));
    m_onlyThis->setToolTip(core::L(QStringLiteral("notes.onlyThisHint")));
    connect(m_onlyThis, &QPushButton::clicked, this, [this] {
        if (const NoteGroup *group = m_model->groupAt(m_list->currentIndex().row()))
            showSnapshotNotes(group->snapshot.id);
    });
    auto *showAll = new PillButton(core::L(QStringLiteral("notes.showAll")), PillButton::Variant::Secondary, m_scopeBar);
    showAll->setIconName(QStringLiteral("close"));
    connect(showAll, &QPushButton::clicked, this, &NotesView::showAllNotes);
    QFont scopeFont = themeFont(QStringLiteral("md"));
    scopeFont.setBold(true);
    m_scopeTitle->setFont(scopeFont);
    m_scopeTitle->setTextFormat(Qt::PlainText);
    auto *scopeRow = new QHBoxLayout(m_scopeBar);
    scopeRow->setContentsMargins(0, 0, 0, 0);
    scopeRow->setSpacing(themeSpace(QStringLiteral("sm")));
    auto *scopeIcon = new QLabel(m_scopeBar);
    scopeIcon->setPixmap(themeIconPixmap(QStringLiteral("snapshot"), Theme::instance().size(QStringLiteral("glyph"), 12),
                                         QStringLiteral("color.state.note")));
    scopeRow->addWidget(scopeIcon);
    scopeRow->addWidget(m_scopeTitle, 1);
    scopeRow->addWidget(showAll);
    m_scopeBar->hide();

    auto *header = new QHBoxLayout;
    header->addWidget(title);
    header->addWidget(m_count, 1, Qt::AlignBottom);
    auto *filters = new QHBoxLayout;
    filters->setSpacing(themeSpace(QStringLiteral("sm")));
    filters->addWidget(m_search, 1);
    filters->addWidget(m_age);
    filters->addWidget(m_mentionsMe);
    auto *box = new QHBoxLayout;
    box->setSpacing(themeSpace(QStringLiteral("sm")));
    box->addWidget(m_text, 1);
    box->addWidget(m_post);
    box->addWidget(m_cancelEdit);
    box->addWidget(m_edit);
    box->addWidget(m_delete);
    box->addWidget(m_onlyThis);
    box->addWidget(m_showSnapshot);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, themeSpace(QStringLiteral("sm")), 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addLayout(header);
    layout->addLayout(filters);
    layout->addWidget(m_scopeBar);
    layout->addWidget(m_stack, 1);
    m_writeRow = new QWidget(this);
    auto *writeLayout = new QVBoxLayout(m_writeRow);
    writeLayout->setContentsMargins(0, 0, 0, 0);
    writeLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    writeLayout->addWidget(m_target);
    writeLayout->addLayout(box);
    layout->addWidget(m_writeRow);
    m_writeRow->setVisible(!m_model->isEmpty());
    updateTarget();
}

void NotesView::setGroups(const QList<NoteGroup> &groups, std::function<QString(const QString &)> emailFor)
{
    const NoteGroup *was = m_model->groupAt(m_list->currentIndex().row());
    const QString snapshotId = was ? was->snapshot.id : QString();
    const int noteRow = m_list->currentIndex().row();
    const int noteIndex = m_model->noteAt(noteRow) ? int(m_model->noteAt(noteRow) - was->notes.constData()) : -1;
    m_allGroups = groups;
    m_emailFor = std::move(emailFor);
    applyFilter();
    if (!snapshotId.isEmpty())
        showNote(snapshotId, noteIndex);
    updateTarget();
}

void NotesView::setPeople(const QList<core::NotePerson> &people)
{
    m_mentions->setPeople(people);
}

void NotesView::applyFilter()
{
    const QString text = m_search->text().trimmed();
    const int days = m_age->currentData().toInt();
    const QDateTime since = days > 0 ? QDateTime::currentDateTime().addDays(-days) : QDateTime();
    const bool onlyMine = m_mentionsMe->isChecked();
    QList<NoteGroup> shown;
    for (const NoteGroup &group : std::as_const(m_allGroups)) {
        if (!m_scope.isEmpty() && group.snapshot.id != m_scope)
            continue;
        NoteGroup kept = group;
        kept.notes.removeIf([&](const core::Note &note) {
            const bool matches = text.isEmpty() || note.text.contains(text, Qt::CaseInsensitive)
                || note.author.contains(text, Qt::CaseInsensitive) || note.file.contains(text, Qt::CaseInsensitive)
                || group.snapshot.subject.contains(text, Qt::CaseInsensitive);
            return !matches || (since.isValid() && note.when < since) || (onlyMine && !NoteCard::tagsMe(note));
        });
        if (!kept.notes.isEmpty())
            shown.append(kept);
    }
    const bool filtered = !text.isEmpty() || days > 0 || onlyMine;
    m_search->setMatchCount(filtered ? int(std::accumulate(shown.cbegin(), shown.cend(), qsizetype(0),
                                                           [](qsizetype sum, const NoteGroup &g) { return sum + g.notes.size(); }))
                                     : -1);
    m_model->setGroups(shown, m_emailFor);
    if (m_model->isEmpty() && filtered)
        m_empty->setText(core::L(QStringLiteral("notes.nothingMatches")), QString());
    else if (m_model->isEmpty())
        m_empty->setText(core::L(QStringLiteral("notes.emptyTitle")), core::L(QStringLiteral("notes.emptyBody")));
    m_stack->setCurrentWidget(m_model->isEmpty() ? static_cast<QWidget *>(m_empty) : m_list);
    if (m_writeRow)
        m_writeRow->setVisible(!m_model->isEmpty());
    m_count->setText(core::Ln(QStringLiteral("notes.countAll"), m_model->noteCount(), {{QStringLiteral("count"), m_model->noteCount()}}));
    const auto scoped = std::find_if(m_allGroups.cbegin(), m_allGroups.cend(), [this](const NoteGroup &group) { return group.snapshot.id == m_scope; });
    m_scopeBar->setVisible(!m_scope.isEmpty());
    if (!m_scope.isEmpty())
        m_scopeTitle->setText(core::L(QStringLiteral("notes.scopeTitle"),
                                      {{QStringLiteral("title"), scoped != m_allGroups.cend() ? scoped->snapshot.subject : QString()}}));
    updateTarget();
}

void NotesView::showSnapshotNotes(const QString &snapshotId)
{
    m_scope = snapshotId;
    applyFilter();
    showNote(snapshotId, 0);
}

void NotesView::showAllNotes()
{
    if (m_scope.isEmpty())
        return;
    const QString was = m_scope;
    m_scope.clear();
    applyFilter();
    showNote(was, 0); // keep the place: the snapshot just looked at, among all the others
}

void NotesView::readWhoIAm()
{
    const QPointer<NotesView> self(this);
    onFinished(this, m_backend.readIdentity([self](const core::Identity &identity) {
        if (!self || identity.email.isEmpty())
            return;
        self->m_me = core::noteUserId(identity.email);
        NoteCard::setMyUserId(self->m_me);
        self->m_list->viewport()->update();
        self->updateTarget();
    }), {}, [](const core::UserFacingError &) {});
}

const core::Note *NotesView::myChosenNote() const
{
    const core::Note *note = m_model->noteAt(m_list->currentIndex().row());
    return note && !m_me.isEmpty() && note->userId == m_me ? note : nullptr;
}

void NotesView::startEditing()
{
    const core::Note *note = myChosenNote();
    if (!note)
        return;
    m_editing = *note;
    m_fileRefs->setStoredText(note->text);
    m_text->setFocus();
    m_post->setText(core::L(QStringLiteral("notes.saveEdit")));
    m_cancelEdit->show();
    updateTarget();
}

void NotesView::stopEditing()
{
    m_editing.reset();
    m_text->clear();
    m_post->setText(core::L(QStringLiteral("notes.post")));
    m_cancelEdit->hide();
    updateTarget();
}

void NotesView::deleteChosen()
{
    const core::Note *note = myChosenNote();
    if (!note)
        return;
    QMessageBox box(QMessageBox::Question, core::L(QStringLiteral("notes.deleteQuestion")),
                    core::L(QStringLiteral("notes.deleteBody")), QMessageBox::NoButton, this);
    QPushButton *remove = box.addButton(core::L(QStringLiteral("notes.deleteConfirm")), QMessageBox::DestructiveRole);
    QPushButton *keep = box.addButton(core::L(QStringLiteral("notes.deleteKeep")), QMessageBox::RejectRole);
    box.setDefaultButton(keep);
    box.exec();
    if (box.clickedButton() != remove)
        return;
    whenSucceeded(this, m_backend.deleteNote(*note), [] {});
}

void NotesView::showNote(const QString &snapshotId, int noteIndex)
{
    int row = m_model->rowFor(snapshotId, noteIndex);
    if (row < 0)
        row = m_model->rowFor(snapshotId, -1);
    if (row < 0)
        return;
    const QModelIndex index = m_model->index(row);
    m_list->setCurrentIndex(index);
    m_list->scrollTo(index, QAbstractItemView::PositionAtCenter);
}

void NotesView::updateTarget()
{
    const NoteGroup *group = m_model->groupAt(m_list->currentIndex().row());
    m_text->setEnabled(group != nullptr || m_editing.has_value());
    m_showSnapshot->setEnabled(group != nullptr);
    m_onlyThis->setVisible(m_scope.isEmpty());
    m_onlyThis->setEnabled(group != nullptr);
    const bool mine = myChosenNote() != nullptr && !m_editing;
    m_edit->setVisible(mine);
    m_delete->setVisible(mine);
    if (m_editing) {
        m_target->setText(core::L(QStringLiteral("notes.editing")));
        return;
    }
    m_target->setText(group ? core::L(QStringLiteral("notes.target"), {{QStringLiteral("title"), group->snapshot.subject}})
                            : core::L(QStringLiteral("notes.pickOne")));
}

void NotesView::postNote()
{
    const NoteGroup *group = m_model->groupAt(m_list->currentIndex().row());
    const QString text = m_fileRefs->storedText();
    if (text.isEmpty() || (!group && !m_editing))
        return;
    m_post->setEnabled(false);
    QPointer<NotesView> self(this);
    if (m_editing) {
        whenSucceeded(this, m_backend.editNote(*m_editing, text, m_mentions->mentions()), [self] {
            if (self)
                self->stopEditing();
        });
        return;
    }
    whenSucceeded(this, m_backend.addNote(group->snapshot, {}, text, m_mentions->mentions()), [self] {
        if (self)
            self->m_text->clear();
    });
}

bool NotesView::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_list->viewport() && event->type() == QEvent::MouseButtonRelease) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        const QModelIndex index = m_list->indexAt(mouse->position().toPoint());
        if (const core::Note *note = m_model->noteAt(index.row()); note && mouse->button() == Qt::LeftButton) {
            const int gap = Theme::instance().size(QStringLiteral("rowGap"), 2);
            const QRect card = m_list->visualRect(index).adjusted(Theme::instance().size(QStringLiteral("note.indent"), 24), gap, 0, -gap);
            if (const QString path = NoteCard::fileRefAt(card, *note, NoteCard::roomy(), mouse->position().toPoint()); !path.isEmpty()) {
                NoteLinks::instance().activate(this, path, note->snapshotId);
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void NotesView::setFileSource(std::function<QStringList()> firstFiles, std::function<QStringList()> allFiles)
{
    m_fileRefs->setSource(std::move(firstFiles), std::move(allFiles));
}

} // namespace gitease::ui
