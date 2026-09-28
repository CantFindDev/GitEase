#include "ui/dialogs/ComponentGalleryDialog.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/Feedback.h"
#include "ui/components/Inputs.h"
#include "ui/components/Labels.h"
#include "ui/components/PopupPanel.h"
#include "ui/theme/Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QScrollArea>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

// A row of widgets, left-aligned with the theme's spacing.
QHBoxLayout *row()
{
    auto *layout = new QHBoxLayout;
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    return layout;
}

} // namespace

ComponentGalleryDialog::ComponentGalleryDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(core::L(QStringLiteral("gallery.title")));
    resize(760, 720);

    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(themeSpace(QStringLiteral("lg")), themeSpace(QStringLiteral("lg")),
                               themeSpace(QStringLiteral("lg")), themeSpace(QStringLiteral("lg")));
    layout->setSpacing(themeSpace(QStringLiteral("sm")));

    auto *header = new PaneHeader(QStringLiteral("changed-files"), core::L(QStringLiteral("gallery.paneTitle")), page);
    header->setIconName(QStringLiteral("changed-files"), QStringLiteral("color.state.modified"));
    header->setSubtitle(core::L(QStringLiteral("gallery.paneSubtitle")));
    header->addAction(new IconButton(QStringLiteral("open-folder"), core::L(QStringLiteral("gallery.iconTip")), page));
    header->addAction(new IconButton(QStringLiteral("more"), core::L(QStringLiteral("gallery.iconTip")), page));
    layout->addWidget(header);
    auto *intro = new QLabel(core::L(QStringLiteral("gallery.intro")), page);
    intro->setWordWrap(true);
    intro->setForegroundRole(QPalette::PlaceholderText);
    layout->addWidget(intro);

    // ---- Buttons ----
    layout->addWidget(new SectionLabel(core::L(QStringLiteral("gallery.buttons")), page));
    auto *buttons = row();
    auto *primary = new PillButton(core::L(QStringLiteral("gallery.primary")), PillButton::Variant::Primary, page);
    primary->setIconName(QStringLiteral("snapshot"));
    buttons->addWidget(primary);
    auto *secondary = new PillButton(core::L(QStringLiteral("gallery.secondary")), PillButton::Variant::Secondary, page);
    secondary->setIconName(QStringLiteral("bring-back"));
    buttons->addWidget(secondary);
    auto *ghost = new PillButton(core::L(QStringLiteral("gallery.ghost")), PillButton::Variant::Ghost, page);
    ghost->setIconName(QStringLiteral("discard"));
    buttons->addWidget(ghost);
    auto *danger = new PillButton(core::L(QStringLiteral("gallery.danger")), PillButton::Variant::Danger, page);
    danger->setIconName(QStringLiteral("discard"));
    buttons->addWidget(danger);
    auto *disabled = new PillButton(core::L(QStringLiteral("gallery.disabled")), PillButton::Variant::Primary, page);
    disabled->setEnabled(false);
    buttons->addWidget(disabled);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    auto *more = row();
    auto *split = new SplitButton(core::L(QStringLiteral("gallery.primary")), core::L(QStringLiteral("gallery.splitMenu")), page);
    split->setIconName(QStringLiteral("snapshot"));
    split->menu()->addAction(core::L(QStringLiteral("gallery.saveOnly")));
    split->menu()->addAction(core::L(QStringLiteral("gallery.saveAndSync")));
    more->addWidget(split);
    more->addWidget(new IconButton(QStringLiteral("refresh"), core::L(QStringLiteral("gallery.iconTip")), page));
    auto *checkable = new IconButton(QStringLiteral("view-split"), core::L(QStringLiteral("gallery.iconTip")), page, false);
    checkable->setCheckable(true);
    checkable->setChecked(true);
    more->addWidget(checkable);
    auto *popupButton = new PillButton(core::L(QStringLiteral("gallery.popup")), PillButton::Variant::Secondary, page);
    popupButton->setIconName(QStringLiteral("chevron-down"));
    auto *popup = new PopupPanel(this);
    popup->addSearch(core::L(QStringLiteral("gallery.search")));
    for (int i = 0; i < 4; ++i) {
        auto *item = new PillButton(core::L(QStringLiteral("gallery.popupItem")), PillButton::Variant::Ghost, popup);
        popup->contentLayout()->addWidget(item);
    }
    popup->footerLayout()->addWidget(new PillButton(core::L(QStringLiteral("gallery.saveAndSync")), PillButton::Variant::Ghost, popup));
    connect(popupButton, &QPushButton::clicked, this, [popup, popupButton] { popup->popup(popupButton, 280); });
    more->addWidget(popupButton);
    more->addStretch(1);
    layout->addLayout(more);

    // ---- Inputs ----
    layout->addWidget(new SectionLabel(core::L(QStringLiteral("gallery.inputs")), page));
    auto *search = new SearchField(core::L(QStringLiteral("gallery.search")), page);
    search->setText(core::L(QStringLiteral("gallery.chipVersion")));
    search->setMatchCount(12);
    layout->addWidget(search);
    auto *toggles = row();
    auto *toggle = new SegmentedToggle(page);
    toggle->addOption(QStringLiteral("tree-view"), core::L(QStringLiteral("gallery.folders")));
    toggle->addOption(QStringLiteral("list-view"), core::L(QStringLiteral("gallery.list")));
    toggle->addOption(QStringLiteral("filter"), core::L(QStringLiteral("gallery.byState")));
    toggles->addWidget(toggle);
    auto *narrow = new SegmentedToggle(page);
    narrow->addOption(QStringLiteral("tree-view"), core::L(QStringLiteral("gallery.folders")));
    narrow->addOption(QStringLiteral("list-view"), core::L(QStringLiteral("gallery.list")));
    narrow->addOption(QStringLiteral("filter"), core::L(QStringLiteral("gallery.byState")));
    narrow->setFixedWidth(narrow->minimumSizeHint().width());
    narrow->setCurrentIndex(1);
    toggles->addWidget(narrow);
    toggles->addStretch(1);
    layout->addLayout(toggles);

    // ---- Labels and status ----
    layout->addWidget(new SectionLabel(core::L(QStringLiteral("gallery.labels")), page));
    auto *chips = row();
    chips->addWidget(new Chip(core::L(QStringLiteral("gallery.chipDefault")), ChipStyle::Neutral, page));
    chips->addWidget(new Chip(core::L(QStringLiteral("gallery.chipHere")), ChipStyle::Accent, page));
    auto *version = new Chip(core::L(QStringLiteral("gallery.chipVersion")), ChipStyle::Version, page);
    version->setDotColor(Theme::instance().versionColor(5));
    chips->addWidget(version);
    auto *badge = new CountBadge(page);
    badge->setCount(3);
    chips->addWidget(badge);
    chips->addWidget(new Avatar(QStringLiteral("Mat Newman"), QStringLiteral("mat@example.com"), QStringLiteral("sm"), page));
    chips->addWidget(new Avatar(QStringLiteral("Ada Lovelace"), QStringLiteral("ada@example.com"), QStringLiteral("md"), page));
    chips->addWidget(new Avatar(QStringLiteral("Işık Özgür"), QStringLiteral("isik@example.com"), QStringLiteral("lg"), page));
    chips->addStretch(1);
    layout->addLayout(chips);

    auto *glyphs = row();
    const std::pair<core::ChangeKind, QString> kinds[] = {
        {core::ChangeKind::New, core::L(QStringLiteral("gallery.added"))},
        {core::ChangeKind::Modified, core::L(QStringLiteral("gallery.modified"))},
        {core::ChangeKind::Deleted, core::L(QStringLiteral("gallery.deleted"))},
        {core::ChangeKind::Renamed, core::L(QStringLiteral("gallery.renamed"))},
        {core::ChangeKind::Conflicted, core::L(QStringLiteral("gallery.conflict"))}};
    for (const auto &[kind, word] : kinds) {
        glyphs->addWidget(new StatusGlyph(kind, word, page));
        glyphs->addWidget(new QLabel(word, page));
    }
    glyphs->addStretch(1);
    layout->addLayout(glyphs);

    // ---- Feedback ----
    layout->addWidget(new SectionLabel(core::L(QStringLiteral("gallery.feedback")), page));
    auto *feedback = row();
    feedback->addWidget(new InlineSpinner(10, page));
    feedback->addWidget(new InlineSpinner(16, page));
    feedback->addStretch(1);
    layout->addLayout(feedback);
    auto *determinate = new ProgressLine(page);
    determinate->setProgress(0.4);
    layout->addWidget(determinate);
    auto *sweeping = new ProgressLine(page);
    sweeping->setProgress(-1);
    layout->addWidget(sweeping);

    // ---- Empty state ----
    layout->addWidget(new SectionLabel(core::L(QStringLiteral("gallery.empty")), page));
    auto *empty = new EmptyState(QStringLiteral("check"), core::L(QStringLiteral("gallery.emptyTitle")), core::L(QStringLiteral("gallery.emptyBody")), page);
    empty->setButton(core::L(QStringLiteral("gallery.emptyButton")), QStringLiteral("open-folder"));
    empty->setMinimumHeight(200);
    layout->addWidget(empty);
    layout->addStretch(1);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(page);
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll);
}

} // namespace gitease::ui
