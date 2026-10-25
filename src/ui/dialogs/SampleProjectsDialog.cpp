#include "ui/dialogs/SampleProjectsDialog.h"

#include "core/i18n/Localization.h"
#include "core/tutorial/SampleProjects.h"
#include "ui/components/Buttons.h"
#include "ui/components/Labels.h"
#include "ui/components/SettingsParts.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Mascot.h"
#include "ui/theme/Theme.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace gitease::ui {

SampleProjectsDialog::SampleProjectsDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(core::L(QStringLiteral("samples.title")));
    setMinimumWidth(560);

    auto *layout = new QVBoxLayout(this);
    const int pad = themeSpace(QStringLiteral("lg"));
    layout->setContentsMargins(pad, pad, pad, pad);
    layout->setSpacing(themeSpace(QStringLiteral("md")));

    // The capybara and one line on what these are.
    auto *top = new QHBoxLayout;
    top->setSpacing(themeSpace(QStringLiteral("md")));
    auto *mascot = new QLabel(this);
    mascot->setPixmap(themeMascot(MascotFace::Joy, QStringLiteral("md")));
    top->addWidget(mascot, 0, Qt::AlignTop);
    top->addWidget(mutedLabel(core::L(QStringLiteral("samples.intro")), QStringLiteral("md"), this), 1);
    layout->addLayout(top);

    const QList<core::SampleProject> samples = core::SampleProject::shipped(core::Localization::instance().language());
    const int iconSize = themeSize(QStringLiteral("icon.lg"), 32);
    for (const core::SampleProject &sample : samples) {
        auto *card = new Card(this);
        auto *row = new QHBoxLayout(card);
        const int inner = themeSpace(QStringLiteral("md"));
        row->setContentsMargins(inner, inner, inner, inner);
        row->setSpacing(themeSpace(QStringLiteral("md")));

        auto *icon = new QLabel(card);
        icon->setPixmap(themeIcon(sample.icon).pixmap(iconSize, iconSize));
        row->addWidget(icon, 0, Qt::AlignTop);

        auto *words = new QVBoxLayout;
        words->setSpacing(themeSpace(QStringLiteral("xs")));
        auto *title = new QLabel(sample.title, card);
        QFont titleFont = themeFont(QStringLiteral("md"));
        titleFont.setBold(true);
        title->setFont(titleFont);
        words->addWidget(title);
        words->addWidget(mutedLabel(sample.description, QStringLiteral("sm"), card));
        row->addLayout(words, 1);

        auto *make = new PillButton(core::L(QStringLiteral("samples.make")), PillButton::Variant::Secondary, card);
        make->setToolTip(core::L(QStringLiteral("samples.makeHint"), {{QStringLiteral("name"), sample.title}}));
        connect(make, &QPushButton::clicked, this, [this, id = sample.id] {
            m_chosen = id;
            accept();
        });
        row->addWidget(make, 0, Qt::AlignVCenter);
        layout->addWidget(card);
    }
    if (samples.isEmpty())
        layout->addWidget(mutedLabel(core::L(QStringLiteral("samples.none")), QStringLiteral("md"), this));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addStretch(1);
    layout->addWidget(buttons);
}

} // namespace gitease::ui
