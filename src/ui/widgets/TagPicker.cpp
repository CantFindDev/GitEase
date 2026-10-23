#include "ui/widgets/TagPicker.h"

#include "core/i18n/Localization.h"
#include "core/local/ProjectConfig.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/OperationFeedback.h"
#include "ui/dialogs/ErrorDialog.h"
#include "ui/TagLook.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/components/Paint.h"
#include "ui/components/PopupPanel.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/tutorial/TourAnchor.h"

#include <QActionGroup>
#include <QApplication>
#include <QColorDialog>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace gitease::ui {
namespace {

/// A round swatch of `color`, for the colour menus.
QIcon swatch(const QColor &color)
{
    const int size = Theme::instance().size(QStringLiteral("icon.sm"), 16);
    const qreal ratio = qApp->devicePixelRatio();
    QPixmap pixmap(QSize(size, size) * ratio);
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawRoundedRect(QRectF(2, 2, size - 4, size - 4), 3, 3);
    return QIcon(pixmap);
}

/// The width the picker opens at. A window size, like a dialog's minimum width, not a token.
constexpr int kPickerWidth = 260;

} // namespace

void applySnapshotTags(QWidget *parent, core::IGitBackend &backend, core::RepositoryState &state, const core::Snapshot &snapshot,
                       const QStringList &ids, const std::optional<QStringList> &was)
{
    const QStringList before = was.value_or(state.tagsOn(snapshot.id));
    state.setTagsOn(snapshot.id, ids);
    QPointer<QWidget> owner(parent);
    QPointer<core::RepositoryState> shown(&state);
    const QString id = snapshot.id;
    onFinished(parent, backend.setSnapshotTags(snapshot, ids), [] {}, [owner, shown, id, before](const core::UserFacingError &error) {
        if (shown)
            shown->setTagsOn(id, before);
        if (error.isError() && owner)
            ErrorDialog::showError(error, owner);
    });
}

void pickSnapshotTags(QWidget *owner, const QRect &globalAnchor, core::IGitBackend &backend, core::RepositoryState &state,
                      const core::Snapshot &snapshot)
{
    const QStringList original = state.tagsOn(snapshot.id);
    QPointer<QWidget> parent(owner);
    QPointer<core::RepositoryState> shown(&state);
    const QString id = snapshot.id;
    TagPicker::open(owner, globalAnchor, state.tagDefinitions(), original,
                    [parent, &backend, shown, snapshot, original](const QStringList &ids) {
                        if (parent && shown)
                            applySnapshotTags(parent, backend, *shown, snapshot, ids, original);
                    },
                    [parent, &backend](const QList<core::TagDefinition> &tags) {
                        if (parent)
                            whenSucceeded(parent, backend.saveTagLists(std::nullopt, tags), [] {});
                    },
                    [shown, id](const QStringList &ids) {
                        if (shown)
                            shown->setTagsOn(id, ids);
                    });
}

void addColorChoices(QMenu *menu, const QString &current, QWidget *dialogParent, std::function<void(const QString &)> chosen)
{
    menu->addSection(core::L(QStringLiteral("tagEditor.colour")));
    auto *group = new QActionGroup(menu);
    for (const QString &key : core::SnapshotTags::paletteKeys()) {
        QAction *action = menu->addAction(swatch(TagLook::resolve(key)), TagLook::paletteName(key));
        action->setCheckable(true);
        action->setChecked(key == current);
        group->addAction(action);
        QObject::connect(action, &QAction::triggered, menu, [chosen, key] { chosen(key); });
    }
    const bool custom = current.startsWith(QLatin1Char('#'));
    QAction *other = menu->addAction(custom ? swatch(QColor(current)) : QIcon(), core::L(QStringLiteral("tagEditor.customColour")));
    other->setCheckable(true);
    other->setChecked(custom);
    group->addAction(other);
    QPointer<QWidget> parent(dialogParent);
    QObject::connect(other, &QAction::triggered, menu, [chosen, current, parent] {
        QTimer::singleShot(0, [chosen, current, parent] {
            const QColor start = TagLook::resolve(current);
            const QColor picked = QColorDialog::getColor(start, parent, core::L(QStringLiteral("tagEditor.customColour")));
            if (picked.isValid())
                chosen(picked.name(QColor::HexRgb).toUpper());
        });
    });
}

/// One tag in the picker: a tick, its chip, and on hover a ⋯ for its menu. Renaming happens in place.
class TagPicker::Row final : public QWidget {
public:
    Row(TagPicker *picker, const core::TagDefinition &tag, bool ticked, QWidget *parent)
        : QWidget(parent)
        , m_picker(picker)
        , m_tag(tag)
        , m_ticked(ticked)
        , m_more(new IconButton(QStringLiteral("dots"), core::L(QStringLiteral("tagPicker.more")), this))
        , m_rename(new QLineEdit(tag.name, this))
    {
        markTourAnchor(this, QStringLiteral("tagPicker.row"));
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(tag.name);
        m_more->hide();
        m_rename->hide();
        connect(m_more, &QToolButton::clicked, this, [this] {
            m_picker->showMenu(m_tag.id, m_more->mapToGlobal(QPoint(0, m_more->height())));
        });
        connect(m_rename, &QLineEdit::editingFinished, this, [this] { finishRename(); });
        m_rename->installEventFilter(this);
    }

    const QString &id() const { return m_tag.id; }
    void setTicked(bool ticked)
    {
        m_ticked = ticked;
        update();
    }

    /// Turns the chip into a text field holding the name.
    void startRename()
    {
        m_rename->setGeometry(textArea());
        m_rename->show();
        m_rename->selectAll();
        m_rename->setFocus();
    }

    QSize sizeHint() const override
    {
        const int padding = themeSpace(QStringLiteral("xs"));
        return {kPickerWidth, int(tagChipSize(m_tag.name, font()).height()) + 2 * padding + 4};
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Theme &theme = Theme::instance();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (underMouse() || hasFocus()) {
            CardStyle style;
            style.hovered = true;
            style.fillToken = QStringLiteral("color.bg.raised");
            paintCard(painter, rect(), style);
        }
        const int box = theme.size(QStringLiteral("icon.sm"), 16);
        const QRect tick(themeSpace(QStringLiteral("xs")), (height() - box) / 2, box, box);
        painter.setPen(QPen(theme.color(m_ticked ? QStringLiteral("color.accent.base") : QStringLiteral("color.text.muted")), 1.2));
        painter.setBrush(m_ticked ? theme.color(QStringLiteral("color.accent.base")) : QColor(Qt::transparent));
        painter.drawRoundedRect(QRectF(tick).adjusted(1.5, 1.5, -1.5, -1.5), 3, 3);
        if (m_ticked)
            painter.drawPixmap(tick, Icons::instance().pixmap(QStringLiteral("check"), box, QStringLiteral("color.text.onAccent")));
        if (!m_rename->isVisible()) {
            const QRect area = textArea();
            const QSizeF chip = tagChipSize(m_tag.name, font());
            paintTagChip(painter, QRectF(area.left(), (height() - chip.height()) / 2, chip.width(), chip.height()), m_tag.name,
                         font(), TagLook::resolve(m_tag.color));
        }
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_rename && event->type() == QEvent::KeyPress) {
            const int key = static_cast<QKeyEvent *>(event)->key();
            if (key == Qt::Key_Return || key == Qt::Key_Enter) {
                finishRename();
                return true;
            }
            if (key == Qt::Key_Escape) {
                m_rename->setText(m_tag.name);
                finishRename();
                return true;
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    void enterEvent(QEnterEvent *event) override
    {
        QWidget::enterEvent(event);
        placeMore();
        m_more->show();
    }

    void leaveEvent(QEvent *event) override
    {
        QWidget::leaveEvent(event);
        m_more->hide();
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        placeMore();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()) && !m_rename->isVisible())
            m_picker->toggle(m_tag.id);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Space || event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            m_picker->toggle(m_tag.id);
            return;
        }
        QWidget::keyPressEvent(event);
    }

private:
    /// Where the chip or the rename field sits: after the tick, before the ⋯.
    QRect textArea() const
    {
        const int box = Theme::instance().size(QStringLiteral("icon.sm"), 16);
        const int left = themeSpace(QStringLiteral("xs")) + box + themeSpace(QStringLiteral("sm"));
        return {left, 2, std::max(0, m_more->x() - left - themeSpace(QStringLiteral("xs"))), height() - 4};
    }

    void placeMore()
    {
        const QSize size = m_more->sizeHint();
        m_more->setGeometry(width() - size.width() - themeSpace(QStringLiteral("xs")), (height() - size.height()) / 2, size.width(),
                            size.height());
    }

    void finishRename()
    {
        if (!m_rename->isVisible())
            return;
        m_rename->hide();
        const QString name = m_rename->text().trimmed();
        if (!name.isEmpty() && name != m_tag.name) {
            auto &list = m_picker->m_definitions;
            const auto it = std::find_if(list.begin(), list.end(), [this](const core::TagDefinition &tag) { return tag.id == m_tag.id; });
            if (it != list.end()) {
                it->name = name;
                m_picker->m_edited = true;
                m_tag.name = name;
            }
        }
        update();
    }

    TagPicker *m_picker;
    core::TagDefinition m_tag;
    bool m_ticked;
    IconButton *m_more;
    QLineEdit *m_rename;
};

/// The last row of the tag picker: a centred (+) that makes a new tag and opens its name for typing.
class AddTagRow final : public QWidget {
public:
    AddTagRow(std::function<void()> add, QWidget *parent)
        : QWidget(parent)
        , m_add(std::move(add))
    {
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setToolTip(core::L(QStringLiteral("tagPicker.add")));
        setAccessibleName(core::L(QStringLiteral("tagPicker.add")));
    }

    QSize sizeHint() const override
    {
        return {kPickerWidth, int(tagChipSize(QStringLiteral("Ag"), font()).height()) + 2 * themeSpace(QStringLiteral("xs")) + 4};
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        const bool over = underMouse() || hasFocus();
        if (over) {
            CardStyle style;
            style.hovered = true;
            style.fillToken = QStringLiteral("color.bg.raised");
            paintCard(painter, rect(), style);
        }
        const int side = Theme::instance().size(QStringLiteral("icon.sm"), 16);
        paintAddCircle(painter, QRectF((width() - side) / 2.0, (height() - side) / 2.0, side, side), over);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
            m_add();
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Space || event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            m_add();
            return;
        }
        QWidget::keyPressEvent(event);
    }

private:
    std::function<void()> m_add;
};

/// One choice in a ChipComboBox's list: a tick when chosen, then its chip or its plain words.
class ChoiceRow final : public QWidget {
public:
    ChoiceRow(const QString &text, const QColor &color, bool chosen, std::function<void()> picked, QWidget *parent)
        : QWidget(parent)
        , m_text(text)
        , m_color(color)
        , m_chosen(chosen)
        , m_picked(std::move(picked))
    {
        markTourAnchor(this, QStringLiteral("choice.row"));
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(text);
    }

    QSize sizeHint() const override
    {
        return {kPickerWidth, int(tagChipSize(m_text, font()).height()) + 2 * themeSpace(QStringLiteral("xs")) + 4};
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Theme &theme = Theme::instance();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (underMouse() || hasFocus()) {
            CardStyle style;
            style.hovered = true;
            style.fillToken = QStringLiteral("color.bg.raised");
            paintCard(painter, rect(), style);
        }
        const int box = theme.size(QStringLiteral("icon.sm"), 16);
        const QRect tick(themeSpace(QStringLiteral("xs")), (height() - box) / 2, box, box);
        if (m_chosen)
            painter.drawPixmap(tick, Icons::instance().pixmap(QStringLiteral("check"), box, QStringLiteral("color.accent.base")));
        const int left = tick.right() + 1 + themeSpace(QStringLiteral("sm"));
        const QSizeF chip = tagChipSize(m_text, font());
        if (m_color.isValid()) {
            paintTagChip(painter, QRectF(left, (height() - chip.height()) / 2, chip.width(), chip.height()), m_text, font(), m_color);
        } else {
            painter.setPen(theme.color(QStringLiteral("color.text.muted")));
            painter.drawText(QRect(left, 0, width() - left, height()), Qt::AlignLeft | Qt::AlignVCenter, m_text);
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
            m_picked();
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Space || event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            m_picked();
            return;
        }
        QWidget::keyPressEvent(event);
    }

private:
    QString m_text;
    QColor m_color;
    bool m_chosen;
    std::function<void()> m_picked;
};

void ChipComboBox::showPopup()
{
    auto *panel = new PopupPanel(this);
    panel->setAttribute(Qt::WA_DeleteOnClose);
    SearchField *filter = panel->addSearch(m_placeholder.isEmpty() ? core::L(QStringLiteral("tagPicker.filter")) : m_placeholder);
    auto *list = new QWidget;
    auto *rows = new QVBoxLayout(list);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(0);
    QList<ChoiceRow *> choices;
    QPointer<PopupPanel> closer(panel);
    for (int i = 0; i < count(); ++i) {
        const QColor color = itemData(i, ColorRole).value<QColor>();
        auto *row = new ChoiceRow(itemText(i), color, i == currentIndex(), [this, i, closer] {
            setCurrentIndex(i);
            if (closer)
                closer->close();
        }, list);
        row->setToolTip(itemData(i, Qt::ToolTipRole).toString());
        rows->addWidget(row);
        choices.append(row);
    }
    rows->addStretch(1);
    connect(filter, &QLineEdit::textChanged, panel, [choices](const QString &text) {
        for (ChoiceRow *row : choices)
            row->setVisible(text.trimmed().isEmpty() || row->accessibleName().contains(text.trimmed(), Qt::CaseInsensitive));
    });
    auto *scroll = new QScrollArea(panel);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(list);
    scroll->viewport()->setAutoFillBackground(false);
    list->setAutoFillBackground(false);
    scroll->setMinimumHeight(std::min(list->sizeHint().height(), Theme::instance().size(QStringLiteral("pane.inspectorMin"), 300)));
    panel->contentLayout()->addWidget(scroll);
    panel->popupAt(this, QRect(mapToGlobal(QPoint(0, 0)), size()), std::max(kPickerWidth * 2 / 3, width()));
}

void TagPicker::open(QWidget *owner, const QRect &globalAnchor, const QList<core::TagDefinition> &definitions,
                     const QStringList &selected, Chosen chosen, Edited edited, Chosen previewed)
{
    auto *panel = new PopupPanel(owner);
    panel->setAttribute(Qt::WA_DeleteOnClose);
    auto *picker = new TagPicker(panel, definitions, selected, std::move(chosen), std::move(edited), std::move(previewed));
    panel->popupAt(owner, globalAnchor, std::max(kPickerWidth, globalAnchor.width()));
    Q_UNUSED(picker);
}

TagPicker::TagPicker(PopupPanel *panel, const QList<core::TagDefinition> &definitions, const QStringList &selected, Chosen chosen,
                     Edited edited, Chosen previewed)
    : QWidget(panel)
    , m_panel(panel)
    , m_rows(new QVBoxLayout)
    , m_definitions(definitions)
    , m_selected(selected)
    , m_selectedAtStart(selected)
    , m_chosen(std::move(chosen))
    , m_editedCallback(std::move(edited))
    , m_previewed(std::move(previewed))
{
    SearchField *filter = m_panel->addSearch(core::L(QStringLiteral("tagPicker.filter")));
    connect(filter, &QLineEdit::textChanged, this, [this](const QString &text) {
        m_filter = text.trimmed();
        refill();
    });
    connect(filter, &QLineEdit::returnPressed, this, [this] {
        if (m_filter.isEmpty())
            return;
        const auto same = std::find_if(m_definitions.cbegin(), m_definitions.cend(), [this](const core::TagDefinition &tag) {
            return tag.name.compare(m_filter, Qt::CaseInsensitive) == 0;
        });
        if (same == m_definitions.cend())
            create(m_filter);
        else
            toggle(same->id);
    });

    auto *list = new QWidget;
    m_rows->setContentsMargins(0, 0, 0, 0);
    m_rows->setSpacing(0);
    auto *listLayout = new QVBoxLayout(list);
    listLayout->setContentsMargins(0, 0, 0, 0);
    listLayout->addLayout(m_rows);
    listLayout->addStretch(1);
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(list);
    scroll->viewport()->setAutoFillBackground(false);
    list->setAutoFillBackground(false);
    scroll->setMaximumHeight(Theme::instance().size(QStringLiteral("pane.inspectorMin"), 300));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(scroll);
    m_panel->contentLayout()->addWidget(this);

    auto *clear = new QPushButton(themeIcon(QStringLiteral("discard")), core::L(QStringLiteral("tagPicker.clear")), m_panel);
    clear->setFlat(true);
    clear->setCursor(Qt::PointingHandCursor);
    connect(clear, &QPushButton::clicked, this, [this] {
        m_selected.clear();
        preview();
        m_panel->close();
    });
    m_panel->footerLayout()->addWidget(clear, 0, Qt::AlignLeft);
    m_panel->installEventFilter(this);
    refill();
}

void TagPicker::refill()
{
    m_rowWidgets.clear();
    while (QLayoutItem *item = m_rows->takeAt(0)) {
        if (QWidget *widget = item->widget())
            widget->deleteLater();
        delete item;
    }
    bool exact = false;
    for (const core::TagDefinition &tag : std::as_const(m_definitions)) {
        if (!m_filter.isEmpty() && !tag.name.contains(m_filter, Qt::CaseInsensitive))
            continue;
        exact = exact || tag.name.compare(m_filter, Qt::CaseInsensitive) == 0;
        auto *row = new Row(this, tag, m_selected.contains(tag.id), this);
        m_rowWidgets.append(row);
        m_rows->addWidget(row);
    }
    if (!m_filter.isEmpty() && !exact) {
        auto *createButton = new QPushButton(themeIcon(QStringLiteral("new-version")),
                                             core::L(QStringLiteral("tagPicker.create"), {{QStringLiteral("name"), m_filter}}), this);
        createButton->setFlat(true);
        createButton->setCursor(Qt::PointingHandCursor);
        const QString name = m_filter;
        connect(createButton, &QPushButton::clicked, this, [this, name] { create(name); });
        m_rows->addWidget(createButton);
    }
    if (m_filter.isEmpty())
        m_rows->addWidget(new AddTagRow([this] { addAndName(); }, this));
    if (m_rows->count() == 0) {
        auto *nothing = new QPushButton(core::L(QStringLiteral("tagPicker.none")), this);
        nothing->setFlat(true);
        nothing->setEnabled(false);
        m_rows->addWidget(nothing);
    }
}

void TagPicker::toggle(const QString &id)
{
    if (m_selected.contains(id))
        m_selected.removeAll(id);
    else
        m_selected.append(id);
    for (Row *row : std::as_const(m_rowWidgets)) {
        if (row->id() == id)
            row->setTicked(m_selected.contains(id));
    }
    preview();
}

void TagPicker::preview()
{
    if (m_previewed)
        m_previewed(m_selected);
}

void TagPicker::create(const QString &name)
{
    QString id = core::ProjectConfig::tagIdFor(name);
    if (id.isEmpty())
        return;
    const auto taken = [this](const QString &candidate) {
        return std::any_of(m_definitions.cbegin(), m_definitions.cend(), [&candidate](const core::TagDefinition &tag) { return tag.id == candidate; });
    };
    for (int n = 2; taken(id); ++n)
        id = core::ProjectConfig::tagIdFor(name) + QLatin1Char('-') + QString::number(n);
    const QStringList &keys = core::SnapshotTags::paletteKeys();
    m_definitions.append({id, name, keys.at(int(m_definitions.size() % keys.size()))});
    m_selected.append(id);
    m_edited = true;
    preview();
    m_filter.clear();
    if (auto *search = m_panel->findChild<SearchField *>())
        search->clear();
    refill();
}

void TagPicker::addAndName()
{
    create(core::L(QStringLiteral("tagPicker.newTagName")));
    const QString id = m_definitions.isEmpty() ? QString() : m_definitions.last().id;
    QPointer<TagPicker> self(this);
    QTimer::singleShot(0, this, [self, id] {
        if (!self)
            return;
        for (Row *row : std::as_const(self->m_rowWidgets)) {
            if (row->id() == id)
                row->startRename();
        }
    });
}

void TagPicker::showMenu(const QString &id, const QPoint &globalPosition)
{
    const auto it = std::find_if(m_definitions.cbegin(), m_definitions.cend(), [&id](const core::TagDefinition &tag) { return tag.id == id; });
    if (it == m_definitions.cend())
        return;
    QMenu menu(this);
    QAction *rename = menu.addAction(themeIcon(QStringLiteral("rename")), core::L(QStringLiteral("tagEditor.rename")));
    QAction *remove = menu.addAction(themeIcon(QStringLiteral("discard")), core::L(QStringLiteral("tagEditor.delete")));
    QPointer<TagPicker> self(this);
    const QList<core::TagDefinition> before = m_definitions;
    const Edited edited = m_editedCallback;
    addColorChoices(&menu, it->color, window(), [self, id, before, edited](const QString &color) {
        if (self) {
            for (core::TagDefinition &tag : self->m_definitions) {
                if (tag.id == id)
                    tag.color = color;
            }
            self->m_edited = true;
            self->refill();
            return;
        }
        QList<core::TagDefinition> after = before;
        for (core::TagDefinition &tag : after) {
            if (tag.id == id)
                tag.color = color;
        }
        if (edited)
            edited(after);
    });
    QAction *picked = menu.exec(globalPosition);
    if (!self)
        return;
    if (picked == rename) {
        for (Row *row : std::as_const(m_rowWidgets)) {
            if (row->id() == id) {
                row->startRename();
                break;
            }
        }
    } else if (picked == remove) {
        m_definitions.removeIf([&id](const core::TagDefinition &tag) { return tag.id == id; });
        m_selected.removeAll(id);
        m_edited = true;
        refill();
    }
}

void TagPicker::finish()
{
    if (m_edited && m_editedCallback)
        m_editedCallback(m_definitions);
    m_edited = false;
    if (m_selected != m_selectedAtStart && m_chosen)
        m_chosen(m_selected);
    m_selectedAtStart = m_selected;
}

bool TagPicker::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_panel && event->type() == QEvent::Hide)
        finish();
    return QWidget::eventFilter(watched, event);
}

} // namespace gitease::ui
