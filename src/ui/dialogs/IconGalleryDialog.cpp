#include "ui/dialogs/IconGalleryDialog.h"

#include "core/i18n/Localization.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QVBoxLayout>

namespace gitease::ui {

IconGalleryDialog::IconGalleryDialog(QWidget *parent)
    : QDialog(parent)
    , m_query(new QLineEdit(this))
    , m_list(new QListWidget(this))
{
    setWindowTitle(core::L(QStringLiteral("iconGallery.title")));
    setMinimumSize(560, 620);

    m_query->setPlaceholderText(core::L(QStringLiteral("iconGallery.search")));
    m_query->setClearButtonEnabled(true);
    m_query->setAccessibleName(core::L(QStringLiteral("iconGallery.search")));

    m_list->setIconSize(QSize(32, 32));
    m_list->setSpacing(themeSpace(QStringLiteral("xs")));
    m_list->setUniformItemSizes(true);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_query, &QLineEdit::textChanged, this, &IconGalleryDialog::refill);
    // A new SVG dropped into the folder should show up here without a restart.
    connect(&Icons::instance(), &Icons::changed, this, &IconGalleryDialog::refill);

    auto *layout = new QVBoxLayout(this);
    const int pad = themeSpace(QStringLiteral("lg"));
    layout->setContentsMargins(pad, pad, pad, pad);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addWidget(m_query);
    layout->addWidget(m_list, 1);
    layout->addWidget(buttons);

    refill();
}

void IconGalleryDialog::refill()
{
    const QString query = m_query->text().trimmed().toLower();
    m_list->clear();
    for (const QString &name : Icons::instance().names()) {
        const QString what = Icons::instance().description(name);
        if (!query.isEmpty() && !name.contains(query) && !what.toLower().contains(query))
            continue;
        auto *item = new QListWidgetItem(themeIcon(name), name + QStringLiteral("\n") + what, m_list);
        item->setToolTip(what);
    }
    setWindowTitle(core::L(QStringLiteral("iconGallery.titleCount"),
                           {{QStringLiteral("count"), QString::number(m_list->count())}}));
}

} // namespace gitease::ui
