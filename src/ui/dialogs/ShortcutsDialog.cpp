#include "ui/dialogs/ShortcutsDialog.h"

#include "core/i18n/Localization.h"
#include "ui/components/Labels.h"
#include "ui/shell/Shortcuts.h"
#include "ui/theme/Theme.h"

#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QScrollArea>
#include <QVBoxLayout>

namespace gitease::ui {

ShortcutsDialog::ShortcutsDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(core::L(QStringLiteral("shortcuts.windowTitle")));
    setMinimumWidth(520);

    auto *body = new QWidget(this);
    auto *grid = new QGridLayout(body);
    grid->setHorizontalSpacing(themeSpace(QStringLiteral("md")));
    grid->setVerticalSpacing(themeSpace(QStringLiteral("xs")));
    int row = 0;
    auto *intro = new QLabel(core::L(QStringLiteral("shortcuts.intro")), body);
    intro->setWordWrap(true);
    intro->setForegroundRole(QPalette::PlaceholderText);
    grid->addWidget(intro, row++, 0, 1, 2);
    bool first = true;
    Shortcuts::Scope scope = Shortcuts::Scope::Project;
    for (const Shortcuts::Entry &entry : Shortcuts::all()) {
        if (first || entry.scope != scope) {
            scope = entry.scope;
            grid->setRowMinimumHeight(row++, themeSpace(QStringLiteral("sm")));
            grid->addWidget(new SectionLabel(Shortcuts::scopeName(scope), body), row++, 0, 1, 2);
            first = false;
        }
        auto *keys = new Chip(Shortcuts::keyText(entry.id), ChipStyle::Neutral, body);
        auto *does = new QLabel(Shortcuts::description(entry.id), body);
        does->setWordWrap(true);
        grid->addWidget(keys, row, 0, Qt::AlignLeft | Qt::AlignVCenter);
        grid->addWidget(does, row++, 1);
    }
    grid->setColumnStretch(1, 1);
    grid->setRowStretch(row, 1);

    auto *scroll = new QScrollArea(this);
    scroll->setWidget(body);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(scroll, 1);
    layout->addWidget(buttons);
    resize(560, 640);
}

} // namespace gitease::ui
