#include "ui/dialogs/ThemeEditorDialog.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/FlowLayout.h"
#include "ui/components/Inputs.h"
#include "ui/components/Labels.h"
#include "ui/components/Paint.h"
#include "ui/components/PanelSurface.h"
#include "ui/components/RowDelegateBase.h"
#include "ui/components/SettingsParts.h"
#include "ui/theme/Theme.h"
#include "ui/theme/ThemeFiles.h"
#include "ui/widgets/CodeEditor.h"
#include "ui/widgets/ColorPicker.h"

#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QTimer>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// The widths of the list of themes and of the picker's side. Window sizes, like a dialog's
/// minimum width, not tokens.
constexpr int kThemesWidth = 256;
constexpr int kPickerWidth = 300;
/// How long after a colour changed the whole program is drawn with it.
constexpr int kPreviewDelayMs = 30;
/// The longest a theme's name may be.
constexpr int kLongestName = 60;

/// What a row of the list of themes carries.
constexpr int kIdRole = Qt::UserRole + 1;       ///< the added theme's id; empty for a built-in one
constexpr int kDarkRole = Qt::UserRole + 2;     ///< whether it is a dark theme
constexpr int kSwatchesRole = Qt::UserRole + 3; ///< a few of its colours, to tell it by
/// What a row of the list of colours carries.
constexpr int kTokenRole = Qt::UserRole + 1; ///< the slot's token; empty for a group's heading
constexpr int kGroupRole = Qt::UserRole + 2; ///< the id of the group it is in

/// The colours a theme is told by in the list: its backgrounds, its accent and its words.
QVariantList swatchesOf(const ThemeDraft &draft)
{
    QVariantList swatches;
    for (const QString &token : {QStringLiteral("color.bg.base"), QStringLiteral("color.bg.panel"), QStringLiteral("color.accent.base"),
                                 QStringLiteral("color.text.primary")})
        swatches.append(draft.color(token));
    return swatches;
}

/// The size of a colour's swatch in a row.
int swatchSize()
{
    return themeSize(QStringLiteral("icon.md"), 20);
}

/// Draws a colour's swatch: a rounded square, outlined so a colour close to the row's still shows.
void paintSwatch(QPainter &painter, const QRectF &rect, const QColor &color)
{
    painter.setPen(QPen(themeColor(QStringLiteral("color.line.subtle")), 1));
    painter.setBrush(color);
    const qreal radius = themeRadius(QStringLiteral("sm"));
    painter.drawRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
}

/// The lists of the editor: no frame, card rows of their own height, hover fading.
void styleList(QListView *list)
{
    list->setFrameShape(QFrame::NoFrame);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setResizeMode(QListView::Adjust);
    list->setMouseTracking(true);
    list->setAttribute(Qt::WA_Hover);
    list->viewport()->setAutoFillBackground(false);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
}

/// A theme in the list: its name, whether it is built in or somebody's own, and a few of its colours.
class ThemeRowDelegate final : public RowDelegateBase {
public:
    using RowDelegateBase::RowDelegateBase;

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return {0, QFontMetrics(themeFont(QStringLiteral("md"))).height() + QFontMetrics(themeFont(QStringLiteral("sm"))).height()
                       + 2 * themeSpace(QStringLiteral("sm")) + themeSize(QStringLiteral("rowGap"), 2)};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRect card = paintRowBackground(*painter, option, RowSurface::Card, QStringLiteral("color.bg.card"));
        const int pad = themeSpace(QStringLiteral("sm"));

        // Its colours at the right, overlapping a little like a fan of paint chips.
        const QVariantList swatches = index.data(kSwatchesRole).toList();
        const int size = swatchSize();
        const int step = size - themeSpace(QStringLiteral("xs"));
        int right = card.right() - pad;
        for (qsizetype i = swatches.size() - 1; i >= 0; --i) {
            paintSwatch(*painter, QRectF(right - size, card.center().y() - size / 2.0 + 0.5, size, size), swatches.at(i).value<QColor>());
            right -= step;
        }
        right -= pad;

        QFont name = themeFont(QStringLiteral("md"));
        name.setBold(true);
        const QFont small = themeFont(QStringLiteral("sm"));
        const QFontMetrics nameMetrics(name);
        const QFontMetrics smallMetrics(small);
        const int left = card.left() + pad;
        const int width = std::max(0, right - left);
        const int top = card.center().y() - (nameMetrics.height() + smallMetrics.height()) / 2;
        painter->setFont(name);
        painter->setPen(themeColor(QStringLiteral("color.text.primary")));
        painter->drawText(QRect(left, top, width, nameMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
                          nameMetrics.elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, width));
        painter->setFont(small);
        painter->setPen(themeColor(QStringLiteral("color.text.muted")));
        const QString kind = core::L(index.data(kIdRole).toString().isEmpty() ? QStringLiteral("themeEditor.builtIn") : QStringLiteral("themeEditor.yours"));
        painter->drawText(QRect(left, top + nameMetrics.height(), width, smallMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
                          smallMetrics.elidedText(kind, Qt::ElideRight, width));
        painter->restore();
    }
};

/// A colour in the list: its swatch, what it is for, and the colour as written; a group's heading
/// is its name alone. A colour that is not the built-in theme's own is written in full ink with a
/// mark before it.
class SlotRowDelegate final : public RowDelegateBase {
public:
    SlotRowDelegate(const ThemeDraft &draft, QObject *parent)
        : RowDelegateBase(parent)
        , m_draft(draft)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &index) const override
    {
        if (index.data(kTokenRole).toString().isEmpty())
            return {0, QFontMetrics(themeFont(QStringLiteral("sm"))).height() + themeSpace(QStringLiteral("lg"))};
        return {0, themeSize(QStringLiteral("row.picker"), 32) + themeSize(QStringLiteral("rowGap"), 2)};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QString token = index.data(kTokenRole).toString();
        const int pad = themeSpace(QStringLiteral("sm"));
        if (token.isEmpty()) {
            QFont heading = themeFont(QStringLiteral("sm"));
            heading.setBold(true);
            painter->setFont(heading);
            painter->setPen(themeColor(QStringLiteral("color.text.muted")));
            painter->drawText(option.rect.adjusted(pad, 0, -pad, -themeSpace(QStringLiteral("xs"))), Qt::AlignLeft | Qt::AlignBottom,
                              index.data(Qt::DisplayRole).toString());
            painter->restore();
            return;
        }
        const QRect card = paintRowBackground(*painter, option, RowSurface::Card, QStringLiteral("color.bg.card"));
        const QColor color = m_draft.color(token);
        const int size = swatchSize();
        int left = card.left() + pad;
        paintSwatch(*painter, QRectF(left, card.center().y() - size / 2.0 + 0.5, size, size), color);
        left += size + pad;

        const bool own = color.rgb() != m_draft.presetColor(token).rgb();
        const QFont mono = themeMonoFont(QStringLiteral("sm"));
        const QString written = color.name(QColor::HexRgb).toUpper();
        const int writtenWidth = fittingWidth(mono, QStringLiteral("#DDDDDD"));
        int right = card.right() - pad;
        painter->setFont(mono);
        painter->setPen(themeColor(own ? QStringLiteral("color.text.primary") : QStringLiteral("color.text.muted")));
        painter->drawText(QRect(right - writtenWidth, card.top(), writtenWidth, card.height()), Qt::AlignRight | Qt::AlignVCenter, written);
        right -= writtenWidth + pad;
        if (own) {
            const qreal dot = themeSpace(QStringLiteral("sm"));
            painter->setPen(Qt::NoPen);
            painter->setBrush(themeColor(QStringLiteral("color.accent.text")));
            painter->drawEllipse(QRectF(right - dot, card.center().y() - dot / 2 + 0.5, dot, dot));
            right -= int(dot) + pad;
        }

        const QFont name = themeFont(QStringLiteral("md"));
        const int width = std::max(0, right - left);
        painter->setFont(name);
        painter->setPen(themeColor(QStringLiteral("color.text.primary")));
        painter->drawText(QRect(left, card.top(), width, card.height()), Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(name).elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, width));
        painter->restore();
    }

private:
    const ThemeDraft &m_draft;
};

} // namespace

ThemeEditorDialog::ThemeEditorDialog(const QString &customTheme, QWidget *parent)
    : QDialog(parent)
    , m_themes(new QListWidget(this))
    , m_search(new SearchField(core::L(QStringLiteral("themeEditor.search")), this))
    , m_slots(new QListView(this))
    , m_slotModel(new QStandardItemModel(this))
    , m_slotName(new QLabel(this))
    , m_slotGroup(mutedLabel(QString(), QStringLiteral("sm"), this))
    , m_picker(new ColorPicker(this))
    , m_codeSample(new CodeEditor(this))
    , m_putBack(new PillButton(QString(), PillButton::Variant::Ghost, this))
    , m_rename(new PillButton(core::L(QStringLiteral("themeEditor.renameMore")), PillButton::Variant::Secondary, this))
    , m_remove(new PillButton(core::L(QStringLiteral("themeEditor.removeMore")), PillButton::Variant::Ghost, this))
    , m_undo(new PillButton(core::L(QStringLiteral("themeEditor.undo")), PillButton::Variant::Ghost, this))
    , m_saveAs(new PillButton(core::L(QStringLiteral("themeEditor.saveAsMore")), PillButton::Variant::Secondary, this))
    , m_save(new PillButton(core::L(QStringLiteral("themeEditor.save")), PillButton::Variant::Primary, this))
    , m_previewSoon(new QTimer(this))
    , m_draft(ThemeDraft::builtIn(Theme::instance().isDark()))
{
    setWindowTitle(core::L(QStringLiteral("themeEditor.title")));
    const int gutter = themeSpace(QStringLiteral("lg"));

    // ---- The themes ----
    styleList(m_themes);
    m_themes->setUniformItemSizes(true);
    m_themes->setItemDelegate(new ThemeRowDelegate(m_themes));
    m_themes->setContextMenuPolicy(Qt::CustomContextMenu);
    m_themes->setAccessibleName(core::L(QStringLiteral("themeEditor.themes")));
    connect(m_themes, &QListWidget::currentItemChanged, this, &ThemeEditorDialog::themeChosen);
    connect(m_themes, &QWidget::customContextMenuRequested, this, &ThemeEditorDialog::showThemeMenu);
    m_rename->setIconName(QStringLiteral("rename"));
    m_remove->setIconName(QStringLiteral("close"));
    m_remove->setInkToken(QStringLiteral("color.action.discard"));
    connect(m_rename, &QPushButton::clicked, this, &ThemeEditorDialog::rename);
    connect(m_remove, &QPushButton::clicked, this, &ThemeEditorDialog::remove);
    auto *themeButtons = new QWidget(this);
    auto *themeFlow = new FlowLayout(themeButtons, themeSpace(QStringLiteral("sm")));
    themeFlow->addWidget(m_rename);
    themeFlow->addWidget(m_remove);

    auto *sidebar = new PanelSurface(QStringLiteral("color.bg.panel"), Qt::RightEdge, this);
    sidebar->setFixedWidth(kThemesWidth);
    auto *sideLayout = new QVBoxLayout(sidebar);
    sideLayout->setContentsMargins(gutter, gutter, gutter, gutter);
    sideLayout->setSpacing(themeSpace(QStringLiteral("md")));
    sideLayout->addWidget(new SectionLabel(core::L(QStringLiteral("themeEditor.themes")), sidebar));
    sideLayout->addWidget(m_themes, 1);
    sideLayout->addWidget(mutedLabel(core::L(QStringLiteral("themeEditor.themesHint")), QStringLiteral("sm"), sidebar));
    sideLayout->addWidget(themeButtons);

    // ---- The colours ----
    styleList(m_slots);
    m_slots->setModel(m_slotModel);
    m_slots->setItemDelegate(new SlotRowDelegate(m_draft, m_slots));
    m_slots->setAccessibleName(core::L(QStringLiteral("themeEditor.colours")));
    connect(m_slots->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex &current) {
        const QString token = current.data(kTokenRole).toString();
        if (!token.isEmpty())
            chooseSlot(token);
    });
    connect(m_search, &SearchField::searchChanged, this, &ThemeEditorDialog::fillSlots);
    auto *slotsLayout = new QVBoxLayout;
    slotsLayout->setContentsMargins(gutter, gutter, gutter, 0);
    slotsLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    slotsLayout->addWidget(m_search);
    slotsLayout->addWidget(m_slots, 1);

    // ---- The chosen colour ----
    QFont nameFont = themeFont(QStringLiteral("title"));
    nameFont.setBold(true);
    m_slotName->setFont(nameFont);
    m_slotName->setWordWrap(true);
    m_putBack->setIconName(QStringLiteral("undo"));
    connect(m_putBack, &QPushButton::clicked, this, [this] { colourEdited(m_draft.presetColor(m_token)); });
    connect(m_picker, &ColorPicker::colorEdited, this, &ThemeEditorDialog::colourEdited);
    // A code colour is chosen: a short piece of code shows all of them as the theme draws them now.
    m_codeSample->setReadOnly(true);
    m_codeSample->setFont(themeMonoFont(QStringLiteral("sm")));
    m_codeSample->setPlainText(core::L(QStringLiteral("themeEditor.codeSample")));
    m_codeSample->setAccessibleName(core::L(QStringLiteral("themeEditor.codeSampleName")));
    m_codeSample->setFocusPolicy(Qt::NoFocus);
    m_codeSample->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_codeSample->hide();
    new SyntaxHighlighter(m_codeSample->document(), QStringLiteral("sample.cs"));
    auto *pickerSide = new QWidget(this);
    pickerSide->setFixedWidth(kPickerWidth);
    auto *pickerLayout = new QVBoxLayout(pickerSide);
    pickerLayout->setContentsMargins(0, gutter, gutter, 0);
    pickerLayout->setSpacing(themeSpace(QStringLiteral("sm")));
    pickerLayout->addWidget(m_slotName);
    pickerLayout->addWidget(m_slotGroup);
    pickerLayout->addSpacing(themeSpace(QStringLiteral("sm")));
    pickerLayout->addWidget(m_picker);
    pickerLayout->addWidget(m_putBack, 0, Qt::AlignLeft);
    // The sample takes the height left over; without it the picker stays at the top.
    pickerLayout->addWidget(m_codeSample, 100);
    pickerLayout->addStretch(1);

    // ---- Keeping it ----
    m_undo->setIconName(QStringLiteral("undo"));
    m_save->setIconName(QStringLiteral("save"));
    connect(m_undo, &QPushButton::clicked, this, [this] {
        m_draft.undoChanges();
        showDraft();
        chooseSlot(m_token);
    });
    connect(m_saveAs, &QPushButton::clicked, this, &ThemeEditorDialog::saveAsNew);
    connect(m_save, &QPushButton::clicked, this, &ThemeEditorDialog::save);
    auto *close = new PillButton(core::L(QStringLiteral("themeEditor.close")), PillButton::Variant::Secondary, this);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    for (PillButton *button : {m_rename, m_remove, m_undo, m_saveAs, m_save, close, m_putBack})
        button->setAutoDefault(false);
    auto *footerLine = new QHBoxLayout;
    footerLine->setContentsMargins(gutter, gutter, gutter, gutter);
    footerLine->setSpacing(themeSpace(QStringLiteral("sm")));
    footerLine->addWidget(m_undo);
    footerLine->addStretch(1);
    footerLine->addWidget(m_saveAs);
    footerLine->addWidget(m_save);
    footerLine->addWidget(close);

    auto *middle = new QHBoxLayout;
    middle->setContentsMargins(0, 0, 0, 0);
    middle->setSpacing(gutter);
    middle->addLayout(slotsLayout, 1);
    middle->addWidget(pickerSide);
    auto *content = new QVBoxLayout;
    content->setContentsMargins(0, 0, 0, 0);
    content->setSpacing(0);
    content->addLayout(middle, 1);
    content->addLayout(footerLine);
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(sidebar);
    layout->addLayout(content, 1);
    setMinimumSize(900, 560);
    resize(1040, 680);

    m_previewSoon->setSingleShot(true);
    m_previewSoon->setInterval(kPreviewDelayMs);
    connect(m_previewSoon, &QTimer::timeout, this, [this] { Theme::instance().preview(m_draft.tokens(), m_draft.isDark()); });
    connect(&Theme::instance(), &Theme::changed, this, [this] {
        m_themes->viewport()->update();
        m_slots->viewport()->update();
    });

    // What is on screen is the theme in use: nothing to show again until another is chosen.
    const bool dark = Theme::instance().isDark();
    {
        const QSignalBlocker quiet(m_themes);
        listThemes(ThemeFiles::pathOf(customTheme).isEmpty() ? QString() : customTheme, dark);
    }
    openTheme(m_themes->currentItem());
    m_openedId = m_id;
    m_openedDark = m_draft.isDark();
    m_search->setFocus();
}

QString ThemeEditorDialog::slotLabel(const QString &token)
{
    const QString id = ThemeDraft::slotId(token);
    // A colour a later GitEase adds before anybody named it is listed by its token.
    if (!core::Localization::instance().has(QStringLiteral("themeEditor.slot.") + id))
        return token;
    return core::L(QStringLiteral("themeEditor.slot.%1").arg(id), {{QStringLiteral("number"), ThemeDraft::slotNumber(token)}});
}

void ThemeEditorDialog::listThemes(const QString &id, bool dark)
{
    const QSignalBlocker quiet(m_themes);
    m_themes->clear();
    const auto add = [this](const QString &name, const QString &themeId, const ThemeDraft &draft) {
        auto *item = new QListWidgetItem(name, m_themes);
        item->setData(kIdRole, themeId);
        item->setData(kDarkRole, draft.isDark());
        item->setData(kSwatchesRole, swatchesOf(draft));
        return item;
    };
    QListWidgetItem *chosen = nullptr;
    for (const bool builtInDark : {true, false}) {
        QListWidgetItem *item = add(core::L(builtInDark ? QStringLiteral("settings.dark") : QStringLiteral("settings.light")), QString(),
                                    ThemeDraft::builtIn(builtInDark));
        if (id.isEmpty() && builtInDark == dark)
            chosen = item;
    }
    for (const InstalledTheme &theme : ThemeFiles::installed()) {
        const std::optional<ThemeDraft> draft = ThemeDraft::fromFile(theme.path);
        if (!draft)
            continue;
        QListWidgetItem *item = add(theme.name, theme.id, *draft);
        if (theme.id == id)
            chosen = item;
    }
    m_themes->setCurrentItem(chosen ? chosen : m_themes->item(0));
}

void ThemeEditorDialog::themeChosen(QListWidgetItem *current, QListWidgetItem *previous)
{
    if (!current)
        return;
    const QString id = current->data(kIdRole).toString();
    const bool dark = current->data(kDarkRole).toBool();
    if (m_draft.isChanged()) {
        if (!leaveChanges()) {
            // Stay on the theme with the changes.
            const QSignalBlocker quiet(m_themes);
            m_themes->setCurrentItem(previous);
            return;
        }
        // Saving them as a new theme listed the themes again, and dropping them leaves the old
        // theme's row showing colours it no longer has: list once more, on the theme asked for.
        listThemes(id, dark);
    }
    openTheme(m_themes->currentItem());
    Theme::instance().preview(m_draft.tokens(), m_draft.isDark());
}

void ThemeEditorDialog::openTheme(QListWidgetItem *item)
{
    if (!item)
        return;
    const QString id = item->data(kIdRole).toString();
    const std::optional<ThemeDraft> own = id.isEmpty() ? std::nullopt : ThemeDraft::fromFile(ThemeFiles::pathOf(id));
    m_draft = own ? *own : ThemeDraft::builtIn(item->data(kDarkRole).toBool());
    m_id = own ? id : QString();
    m_name = item->text();
    fillSlots();
    refreshButtons();
}

void ThemeEditorDialog::fillSlots()
{
    const QStringList terms = m_search->text().simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    m_slotModel->clear();
    QModelIndex chosen;
    QModelIndex first;
    int matches = 0;
    for (const ThemeSlotGroup &group : m_draft.groups()) {
        const QString groupName = core::L(QStringLiteral("themeEditor.group.%1").arg(group.id));
        QList<QStandardItem *> rows;
        for (const QString &token : group.tokens) {
            const QString label = slotLabel(token);
            const QString words = label + QLatin1Char(' ') + groupName + QLatin1Char(' ') + m_draft.color(token).name();
            if (!std::all_of(terms.cbegin(), terms.cend(), [&words](const QString &term) { return words.contains(term, Qt::CaseInsensitive); }))
                continue;
            auto *row = new QStandardItem(label);
            row->setData(token, kTokenRole);
            row->setData(group.id, kGroupRole);
            rows.append(row);
        }
        if (rows.isEmpty())
            continue;
        auto *heading = new QStandardItem(groupName);
        heading->setFlags(Qt::NoItemFlags);
        m_slotModel->appendRow(heading);
        for (QStandardItem *row : std::as_const(rows)) {
            m_slotModel->appendRow(row);
            ++matches;
            if (!first.isValid())
                first = row->index();
            if (row->data(kTokenRole).toString() == m_token)
                chosen = row->index();
        }
    }
    m_search->setMatchCount(terms.isEmpty() ? -1 : matches);
    if (!chosen.isValid())
        chosen = first;
    if (chosen.isValid()) {
        m_slots->setCurrentIndex(chosen);
        chooseSlot(chosen.data(kTokenRole).toString());
    }
}

void ThemeEditorDialog::chooseSlot(const QString &token)
{
    if (token.isEmpty())
        return;
    m_token = token;
    m_slotName->setText(slotLabel(token));
    bool code = false;
    for (const ThemeSlotGroup &group : m_draft.groups()) {
        if (group.tokens.contains(token)) {
            m_slotGroup->setText(core::L(QStringLiteral("themeEditor.groupHint.%1").arg(group.id)));
            code = group.id == QStringLiteral("code");
        }
    }
    m_codeSample->setVisible(code);
    m_picker->setColor(m_draft.color(token));
    refreshButtons();
}

void ThemeEditorDialog::colourEdited(const QColor &color)
{
    if (m_token.isEmpty())
        return;
    m_draft.setColor(m_token, color);
    m_picker->setColor(color);
    if (QListWidgetItem *item = m_themes->currentItem())
        item->setData(kSwatchesRole, swatchesOf(m_draft));
    m_slots->viewport()->update();
    refreshButtons();
    m_previewSoon->start();
}

void ThemeEditorDialog::showDraft()
{
    if (QListWidgetItem *item = m_themes->currentItem())
        item->setData(kSwatchesRole, swatchesOf(m_draft));
    m_slots->viewport()->update();
    refreshButtons();
    Theme::instance().preview(m_draft.tokens(), m_draft.isDark());
}

void ThemeEditorDialog::refreshButtons()
{
    const bool own = !m_id.isEmpty();
    const bool changed = m_draft.isChanged();
    // A built-in theme is never written over, so it has nothing to save, rename or remove.
    m_rename->setVisible(own);
    m_remove->setVisible(own);
    m_save->setVisible(own);
    m_save->setEnabled(changed);
    m_undo->setEnabled(changed);
    m_saveAs->setVariant(own ? PillButton::Variant::Secondary : PillButton::Variant::Primary);
    m_putBack->setText(core::L(m_draft.isDark() ? QStringLiteral("themeEditor.putBackDark") : QStringLiteral("themeEditor.putBackLight")));
    m_putBack->setEnabled(!m_token.isEmpty() && m_draft.color(m_token).rgb() != m_draft.presetColor(m_token).rgb());
}

bool ThemeEditorDialog::acceptsHardToRead()
{
    if (!m_draft.isHardToRead())
        return true;
    QMessageBox box(QMessageBox::Warning, core::L(QStringLiteral("themeEditor.hardToReadTitle")), core::L(QStringLiteral("themeEditor.hardToRead")),
                    QMessageBox::NoButton, this);
    box.setInformativeText(core::L(QStringLiteral("themeEditor.hardToReadWayBack")));
    QPushButton *keep = box.addButton(core::L(QStringLiteral("themeEditor.saveAnyway")), QMessageBox::AcceptRole);
    QPushButton *back = box.addButton(core::L(QStringLiteral("themeEditor.keepEditing")), QMessageBox::RejectRole);
    box.setDefaultButton(back);
    box.setEscapeButton(back);
    box.exec();
    return box.clickedButton() == keep;
}

bool ThemeEditorDialog::save()
{
    if (m_id.isEmpty())
        return saveAsNew();
    if (!m_draft.isChanged())
        return true;
    if (!acceptsHardToRead())
        return false;
    if (ThemeFiles::save(m_name, m_draft.toJson(m_name)).isEmpty()) {
        QMessageBox::warning(this, core::L(QStringLiteral("themeEditor.title")),
                             core::L(QStringLiteral("themeEditor.notSaved"), {{QStringLiteral("name"), m_name}}));
        return false;
    }
    m_draft.markSaved();
    refreshButtons();
    return true;
}

QString ThemeEditorDialog::askName(const QString &title, const QString &start, const QString &ownId)
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, title, core::L(QStringLiteral("themeEditor.namePrompt")), QLineEdit::Normal, start, &ok)
                             .simplified().left(kLongestName);
    if (!ok || name.isEmpty())
        return {};
    // Two themes can't share a file, and one called like a built-in theme could not be told from it.
    const bool builtIn = name.compare(core::L(QStringLiteral("settings.dark")), Qt::CaseInsensitive) == 0
                         || name.compare(core::L(QStringLiteral("settings.light")), Qt::CaseInsensitive) == 0;
    const QString id = ThemeFiles::idOf(name);
    if (builtIn || (id != ownId && !ThemeFiles::pathOf(id).isEmpty())) {
        QMessageBox::information(this, title, core::L(QStringLiteral("themeEditor.nameTaken"), {{QStringLiteral("name"), name}}));
        return {};
    }
    return name;
}

bool ThemeEditorDialog::saveAsNew()
{
    if (!acceptsHardToRead())
        return false;
    const QString start = m_id.isEmpty() ? core::L(QStringLiteral("themeEditor.nameOfMine"), {{QStringLiteral("name"), m_name}})
                                         : core::L(QStringLiteral("themeEditor.nameOfCopy"), {{QStringLiteral("name"), m_name}});
    const QString name = askName(core::L(QStringLiteral("themeEditor.saveAsTitle")), start, QString());
    if (name.isEmpty())
        return false;
    const QString id = ThemeFiles::save(name, m_draft.toJson(name));
    if (id.isEmpty()) {
        QMessageBox::warning(this, core::L(QStringLiteral("themeEditor.saveAsTitle")),
                             core::L(QStringLiteral("themeEditor.notSaved"), {{QStringLiteral("name"), name}}));
        return false;
    }
    // The new theme is the one being edited now; the one it was made from keeps its own colours.
    m_draft.markSaved();
    listThemes(id, m_draft.isDark());
    openTheme(m_themes->currentItem());
    Theme::instance().preview(m_draft.tokens(), m_draft.isDark());
    return true;
}

void ThemeEditorDialog::rename()
{
    if (m_id.isEmpty())
        return;
    const QString name = askName(core::L(QStringLiteral("themeEditor.renameTitle")), m_name, m_id);
    if (name.isEmpty() || name == m_name)
        return;
    // The file is renamed with what it holds; changes not saved yet stay changes not saved.
    const std::optional<ThemeDraft> kept = ThemeDraft::fromFile(ThemeFiles::pathOf(m_id));
    const QString id = kept ? ThemeFiles::save(name, kept->toJson(name)) : QString();
    if (id.isEmpty()) {
        QMessageBox::warning(this, core::L(QStringLiteral("themeEditor.renameTitle")),
                             core::L(QStringLiteral("themeEditor.notSaved"), {{QStringLiteral("name"), name}}));
        return;
    }
    if (id != m_id)
        ThemeFiles::remove(m_id);
    if (m_openedId == m_id)
        m_openedId = id;
    m_id = id;
    m_name = name;
    listThemes(id, m_draft.isDark());
    if (QListWidgetItem *item = m_themes->currentItem())
        item->setData(kSwatchesRole, swatchesOf(m_draft));
    refreshButtons();
}

void ThemeEditorDialog::remove()
{
    if (m_id.isEmpty())
        return;
    QMessageBox box(QMessageBox::Question, core::L(QStringLiteral("themeEditor.removeTitle")),
                    core::L(QStringLiteral("themeEditor.removeQuestion"), {{QStringLiteral("name"), m_name}}), QMessageBox::NoButton, this);
    box.setInformativeText(core::L(QStringLiteral("themeEditor.removeLoses")));
    QPushButton *confirm = box.addButton(core::L(QStringLiteral("themeEditor.removeConfirm")), QMessageBox::DestructiveRole);
    QPushButton *cancel = box.addButton(core::L(QStringLiteral("themeEditor.removeCancel")), QMessageBox::RejectRole);
    box.setDefaultButton(cancel);
    box.setEscapeButton(cancel);
    box.exec();
    if (box.clickedButton() != confirm)
        return;
    ThemeFiles::remove(m_id);
    // Back to the built-in theme it was made from.
    const bool dark = m_draft.isDark();
    m_draft = ThemeDraft::builtIn(dark);
    listThemes(QString(), dark);
    openTheme(m_themes->currentItem());
    Theme::instance().preview(m_draft.tokens(), m_draft.isDark());
}

bool ThemeEditorDialog::leaveChanges()
{
    QMessageBox box(QMessageBox::Question, core::L(QStringLiteral("themeEditor.unsavedTitle")),
                    core::L(QStringLiteral("themeEditor.unsavedQuestion"), {{QStringLiteral("name"), m_name}}), QMessageBox::NoButton, this);
    QPushButton *keep = box.addButton(core::L(m_id.isEmpty() ? QStringLiteral("themeEditor.saveAsMore") : QStringLiteral("themeEditor.save")),
                                      QMessageBox::AcceptRole);
    QPushButton *drop = box.addButton(core::L(QStringLiteral("themeEditor.dontSave")), QMessageBox::DestructiveRole);
    QPushButton *cancel = box.addButton(core::L(QStringLiteral("themeEditor.keepEditing")), QMessageBox::RejectRole);
    box.setDefaultButton(keep);
    box.setEscapeButton(cancel);
    box.exec();
    if (box.clickedButton() == keep)
        return save();
    if (box.clickedButton() != drop)
        return false;
    m_draft.undoChanges();
    return true;
}

void ThemeEditorDialog::done(int result)
{
    if (m_draft.isChanged() && !leaveChanges())
        return;
    m_previewSoon->stop();
    QDialog::done(result);
}

void ThemeEditorDialog::showThemeMenu(const QPoint &position)
{
    QListWidgetItem *item = m_themes->itemAt(position);
    if (!item)
        return;
    const QString id = item->data(kIdRole).toString();
    const bool dark = item->data(kDarkRole).toBool();
    if (item != m_themes->currentItem())
        m_themes->setCurrentItem(item);
    // Choosing it may have been refused, to stay with changes not saved.
    if (id != m_id || dark != m_draft.isDark())
        return;
    QMenu menu(this);
    menu.addAction(core::L(QStringLiteral("themeEditor.saveAsMore")), this, &ThemeEditorDialog::saveAsNew);
    if (!m_id.isEmpty()) {
        menu.addAction(core::L(QStringLiteral("themeEditor.renameMore")), this, &ThemeEditorDialog::rename);
        menu.addAction(core::L(QStringLiteral("themeEditor.removeMore")), this, &ThemeEditorDialog::remove);
    }
    menu.exec(m_themes->viewport()->mapToGlobal(position));
}

} // namespace gitease::ui
