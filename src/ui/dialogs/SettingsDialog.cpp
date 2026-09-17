#include "ui/dialogs/SettingsDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QVBoxLayout>

namespace gitease::ui {

SettingsDialog::SettingsDialog(app::ThemeMode currentTheme, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Settings"));

    auto *theme = new QComboBox(this);
    theme->addItem(tr("Dark"), int(app::ThemeMode::Dark));
    theme->addItem(tr("Light"), int(app::ThemeMode::Light));
    theme->addItem(tr("Same as my computer"), int(app::ThemeMode::System));
    theme->setCurrentIndex(theme->findData(int(currentTheme)));
    connect(theme, &QComboBox::currentIndexChanged, this, [this, theme] {
        emit themeModeChanged(app::ThemeMode(theme->currentData().toInt()));
    });

    auto *form = new QFormLayout;
    form->addRow(tr("Appearance:"), theme);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addStretch();
    layout->addWidget(buttons);
    setMinimumWidth(360);
}

} // namespace gitease::ui
