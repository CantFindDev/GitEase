#include "ui/components/PanelSurface.h"
#include "ui/dialogs/SettingsDialog.h"

#include "app/settings/AppSettings.h"
#include "core/i18n/Localization.h"
#include "core/local/ProjectConfig.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/components/SettingsParts.h"
#include "ui/dialogs/TagListsDialog.h"
#include "ui/dialogs/ThemeEditorDialog.h"
#include "ui/media/ProducerTagPlayer.h"
#include "ui/shell/RailNav.h"
#include "ui/theme/Icons.h"
#include "ui/components/FlowLayout.h"
#include "ui/theme/Theme.h"
#include "ui/theme/ThemeFiles.h"

#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSlider>
#include "ui/shell/Profile.h"

#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>

namespace gitease::ui {
namespace {

/// The width of every control on the right of a row, so they line up down the card. A window size,
/// like a dialog's minimum width, not a token.
constexpr int kControlWidth = 220;
/// The width of the list of sections on the left.
constexpr int kSidebarWidth = 264;
/// One gigabyte, for the size limits offered.
constexpr qint64 kGigabyte = qint64(1024) * 1024 * 1024;

/// A combo box at the shared control width.
QComboBox *choice(QWidget *parent)
{
    auto *combo = new QComboBox(parent);
    combo->setFixedWidth(kControlWidth);
    return combo;
}

} // namespace

SettingsDialog::SettingsDialog(app::AppSettings &settings, QWidget *parent)
    : QDialog(parent)
    , m_settings(settings)
    , m_search(new SearchField(core::L(QStringLiteral("settings.search")), this))
    , m_nav(new RailNav(this))
    , m_scroll(new QScrollArea(this))
    , m_page(new QWidget(m_scroll))
    , m_nothingFound(mutedLabel(core::L(QStringLiteral("settings.nothingFound")), QStringLiteral("md"), m_page))
{
    setWindowTitle(core::L(QStringLiteral("settings.settings")));
    auto *pageLayout = new QVBoxLayout(m_page);
    const int gutter = themeSpace(QStringLiteral("lg"));
    pageLayout->setContentsMargins(gutter, gutter, gutter, gutter);
    pageLayout->setSpacing(themeSpace(QStringLiteral("xl")));
    m_nothingFound->hide();

    const int look = addSection(core::L(QStringLiteral("settings.groupAppearance")), QString(), QStringLiteral("eye"));
    auto *theme = choice(this);
    auto *removeTheme = new PillButton(core::L(QStringLiteral("settings.themeRemove")), PillButton::Variant::Ghost, this);
    // The built-in choices, then the themes added from files; a built-in holds its mode, an added one its id.
    const auto listThemes = [this, theme, removeTheme] {
        const QSignalBlocker quiet(theme);
        theme->clear();
        theme->addItem(core::L(QStringLiteral("settings.dark")), int(app::ThemeMode::Dark));
        theme->addItem(core::L(QStringLiteral("settings.light")), int(app::ThemeMode::Light));
        theme->addItem(core::L(QStringLiteral("settings.sameMyComputer")), int(app::ThemeMode::System));
        for (const InstalledTheme &added : ThemeFiles::installed())
            theme->addItem(added.name, added.id);
        int chosen = m_settings.customTheme().isEmpty() ? -1 : theme->findData(m_settings.customTheme());
        if (chosen < 0)
            chosen = theme->findData(int(m_settings.themeMode()));
        theme->setCurrentIndex(chosen);
        removeTheme->setEnabled(theme->currentData().typeId() == QMetaType::QString);
    };
    connect(theme, &QComboBox::currentIndexChanged, this, [this, theme, removeTheme] {
        const QVariant chosen = theme->currentData();
        const bool added = chosen.typeId() == QMetaType::QString;
        removeTheme->setEnabled(added);
        if (added)
            emit customThemeChanged(chosen.toString());
        else
            emit themeModeChanged(app::ThemeMode(chosen.toInt()));
    });
    addRow(look, core::L(QStringLiteral("settings.appearance")), core::L(QStringLiteral("settings.appearanceHint")), theme);

    // The theme editor: the theme chosen in it when it closes is the one in use, and whatever it
    // showed meanwhile is put back by applying that one for real.
    auto *editThemes = new PillButton(core::L(QStringLiteral("settings.themeEdit")), PillButton::Variant::Secondary, this);
    editThemes->setIconName(QStringLiteral("edit-file"));
    connect(editThemes, &QPushButton::clicked, this, [this, listThemes] {
        ThemeEditorDialog editor(m_settings.customTheme(), this);
        editor.exec();
        if (!editor.chosenCustom().isEmpty()) {
            m_settings.setCustomTheme(editor.chosenCustom());
            emit customThemeChanged(editor.chosenCustom());
        } else if (editor.choiceChanged()) {
            emit themeModeChanged(editor.chosenDark() ? app::ThemeMode::Dark : app::ThemeMode::Light);
        } else {
            emit themeModeChanged(m_settings.themeMode());
        }
        listThemes();
    });
    addRow(look, core::L(QStringLiteral("settings.themeEditLabel")), core::L(QStringLiteral("settings.themeEditHint")), editThemes);

    // Themes as files: add one somebody made, save the one on screen to hand on or to change, remove one.
    const QString themeFilter = core::L(QStringLiteral("settings.themeFilter"), {{QStringLiteral("suffix"), ThemeFiles::suffix()}});
    auto *addTheme = new PillButton(core::L(QStringLiteral("settings.themeAdd")), PillButton::Variant::Secondary, this);
    addTheme->setIconName(QStringLiteral("open-folder"));
    connect(addTheme, &QPushButton::clicked, this, [this, listThemes, themeFilter] {
        const QString path = QFileDialog::getOpenFileName(this, core::L(QStringLiteral("settings.themeAddTitle")),
                                                          QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), themeFilter);
        if (path.isEmpty())
            return;
        QString complaint;
        const QString id = ThemeFiles::add(path, &complaint);
        if (id.isEmpty()) {
            QMessageBox box(QMessageBox::Warning, core::L(QStringLiteral("settings.themeAddTitle")),
                            core::L(QStringLiteral("settings.themeNotUsable"), {{QStringLiteral("file"), QFileInfo(path).fileName()}}),
                            QMessageBox::Ok, this);
            box.setDetailedText(complaint);
            box.exec();
            return;
        }
        m_settings.setCustomTheme(id);
        listThemes();
        emit customThemeChanged(id);
    });
    auto *saveTheme = new PillButton(core::L(QStringLiteral("settings.themeSave")), PillButton::Variant::Secondary, this);
    saveTheme->setIconName(QStringLiteral("save"));
    connect(saveTheme, &QPushButton::clicked, this, [this, themeFilter] {
        const QString start = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
                                  .filePath(ThemeFiles::fileName(core::L(QStringLiteral("settings.themeMine"))));
        QString path = QFileDialog::getSaveFileName(this, core::L(QStringLiteral("settings.themeSaveTitle")), start, themeFilter);
        if (path.isEmpty())
            return;
        if (QFileInfo(path).suffix().isEmpty())
            path += QLatin1Char('.') + ThemeFiles::suffix();
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(Theme::instance().exported(QFileInfo(path).completeBaseName())) < 0 || !file.commit()) {
            QMessageBox::warning(this, core::L(QStringLiteral("settings.themeSaveTitle")),
                                 core::L(QStringLiteral("settings.themeNotSaved"), {{QStringLiteral("file"), QFileInfo(path).fileName()}}));
        }
    });
    removeTheme->setIconName(QStringLiteral("close"));
    removeTheme->setInkToken(QStringLiteral("color.action.discard"));
    removeTheme->setToolTip(core::L(QStringLiteral("settings.themeRemoveHint")));
    connect(removeTheme, &QPushButton::clicked, this, [this, theme, listThemes] {
        if (theme->currentData().typeId() != QMetaType::QString)
            return;
        const auto answer = QMessageBox::question(this, core::L(QStringLiteral("settings.themeRemoveTitle")),
                                                  core::L(QStringLiteral("settings.themeRemoveQuestion"), {{QStringLiteral("name"), theme->currentText()}}),
                                                  QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer != QMessageBox::Yes)
            return;
        ThemeFiles::remove(theme->currentData().toString());
        m_settings.setCustomTheme({});
        listThemes();
        emit themeModeChanged(m_settings.themeMode());
    });
    auto *themeButtons = new QWidget(this);
    auto *themeFlow = new FlowLayout(themeButtons, themeSpace(QStringLiteral("sm")));
    for (PillButton *button : {addTheme, saveTheme, removeTheme})
        themeFlow->addWidget(button);
    addRow(look, core::L(QStringLiteral("settings.themeFiles")), core::L(QStringLiteral("settings.themeFilesHint")), themeButtons);

    auto *motion = choice(this);
    motion->addItem(core::L(QStringLiteral("settings.animationsSystem")), int(app::AnimationMode::System));
    motion->addItem(core::L(QStringLiteral("settings.animationsAlways")), int(app::AnimationMode::Always));
    motion->addItem(core::L(QStringLiteral("settings.animationsNever")), int(app::AnimationMode::Never));
    connect(motion, &QComboBox::currentIndexChanged, this, [this, motion] {
        emit animationModeChanged(app::AnimationMode(motion->currentData().toInt()));
    });
    addRow(look, core::L(QStringLiteral("settings.animations")), core::L(QStringLiteral("settings.animationsHint")), motion);

    auto *language = choice(this);
    QString languageWords;
    for (const core::Localization::Language &one : core::Localization::availableLanguages()) {
        language->addItem(one.name, one.code);
        languageWords += QLatin1Char(' ') + one.name;
    }
    connect(language, &QComboBox::currentIndexChanged, this, [this, language] {
        m_settings.setLanguage(language->currentData().toString());
        emit wordingChanged();
    });
    addRow(look, core::L(QStringLiteral("settings.language")), core::L(QStringLiteral("settings.languageHint")), language);
    m_rows.last().words += languageWords;

    const int profiles = addSection(core::L(QStringLiteral("profiles.settingsGroup")), core::L(QStringLiteral("profiles.settingsHint")),
                                    QStringLiteral("account"));
    auto *askAtStart = new Switch(this);
    askAtStart->setChecked(Profile::instance().askAtStart());
    connect(askAtStart, &Switch::toggled, this, [](bool on) { Profile::instance().setAskAtStart(on); });
    addRow(profiles, core::L(QStringLiteral("profiles.askAtStart")), core::L(QStringLiteral("profiles.askAtStartHint")), askAtStart);
    auto *switchProfile = new PillButton(core::L(QStringLiteral("profiles.switchMore")), PillButton::Variant::Secondary, this);
    switchProfile->setIconName(QStringLiteral("switch-profile"));
    connect(switchProfile, &QPushButton::clicked, this, [this] {
        accept();
        Profile::instance().requestPicker();
    });
    addRow(profiles, core::L(QStringLiteral("profiles.switchLabel")), core::L(QStringLiteral("profiles.switchHint")), switchProfile);

    const int backups = addSection(core::L(QStringLiteral("settings.safetyBackups")), core::L(QStringLiteral("settings.safetyBackupsHint")),
                                   QStringLiteral("put-aside"));
    auto *keep = new QSpinBox(this);
    keep->setRange(1, 50);
    keep->setFixedWidth(kControlWidth);
    connect(keep, &QSpinBox::valueChanged, this, [this](int count) { m_settings.setBackupKeepCount(count); });
    addRow(backups, core::L(QStringLiteral("settings.backupsKeep")), QString(), keep);

    auto *space = choice(this);
    for (const qint64 bytes : {kGigabyte / 2, kGigabyte, 2 * kGigabyte, 5 * kGigabyte, 10 * kGigabyte})
        space->addItem(QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat), bytes);
    space->addItem(core::L(QStringLiteral("settings.backupsNoLimit")), qint64(0));
    connect(space, &QComboBox::currentIndexChanged, this, [this, space] {
        m_settings.setBackupMaxBytes(space->currentData().toLongLong());
    });
    addRow(backups, core::L(QStringLiteral("settings.backupsSpace")), QString(), space);
    auto *askLineUp = new Switch(this);
    connect(askLineUp, &Switch::toggled, this, [this](bool on) { m_settings.setAskBeforeLineUpUpload(on); });
    addRow(backups, core::L(QStringLiteral("settings.askBeforeLineUpUpload")), core::L(QStringLiteral("settings.askBeforeLineUpUploadHint")),
           askLineUp);

    const int ahead = addSection(core::L(QStringLiteral("settings.groupBigFiles")), core::L(QStringLiteral("settings.groupBigFilesHint")),
                                 QStringLiteral("big-file"));
    auto *aheadOn = new Switch(this);
    addRow(ahead, core::L(QStringLiteral("settings.downloadAhead")), core::L(QStringLiteral("settings.downloadAheadHint")), aheadOn);
    auto *aheadMetered = new Switch(this);
    connect(aheadMetered, &Switch::toggled, this, [this](bool on) { m_settings.setDownloadAheadOnMetered(on); });
    addRow(ahead, core::L(QStringLiteral("settings.downloadAheadMetered")), core::L(QStringLiteral("settings.downloadAheadMeteredHint")),
           aheadMetered);
    // A ready-made limit, or any size typed in the box under it; the two follow each other.
    auto *aheadLimit = choice(this);
    for (const qint64 bytes : {kGigabyte / 2, 2 * kGigabyte, 10 * kGigabyte})
        aheadLimit->addItem(QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat), bytes);
    aheadLimit->addItem(core::L(QStringLiteral("settings.backupsNoLimit")), qint64(0));
    aheadLimit->addItem(core::L(QStringLiteral("settings.downloadAheadOwnSize")), qint64(-1));
    addRow(ahead, core::L(QStringLiteral("settings.downloadAheadLimit")), core::L(QStringLiteral("settings.downloadAheadLimitHint")),
           aheadLimit);
    auto *aheadSize = new QDoubleSpinBox(this);
    aheadSize->setRange(0.1, 1000.0);
    aheadSize->setDecimals(1);
    aheadSize->setSingleStep(0.5);
    aheadSize->setSuffix(core::L(QStringLiteral("settings.gigabytesSuffix")));
    aheadSize->setFixedWidth(kControlWidth);
    addRow(ahead, core::L(QStringLiteral("settings.downloadAheadExact")), QString(), aheadSize);
    const auto showAheadLimit = [aheadLimit, aheadSize](qint64 bytes) {
        const QSignalBlocker blockLimit(aheadLimit);
        const QSignalBlocker blockSize(aheadSize);
        const int preset = aheadLimit->findData(bytes);
        aheadLimit->setCurrentIndex(preset >= 0 ? preset : aheadLimit->findData(qint64(-1)));
        aheadSize->setEnabled(bytes > 0);
        if (bytes > 0)
            aheadSize->setValue(double(bytes) / double(kGigabyte));
    };
    connect(aheadLimit, &QComboBox::currentIndexChanged, this, [this, aheadLimit, aheadSize, showAheadLimit] {
        qint64 bytes = aheadLimit->currentData().toLongLong();
        if (bytes < 0) // "A size of my own": start from what the box says
            bytes = qint64(aheadSize->value() * double(kGigabyte));
        m_settings.setDownloadAheadMaxFileBytes(bytes);
        showAheadLimit(bytes);
    });
    connect(aheadSize, &QDoubleSpinBox::valueChanged, this, [this, showAheadLimit](double gigabytes) {
        const qint64 bytes = qint64(gigabytes * double(kGigabyte));
        m_settings.setDownloadAheadMaxFileBytes(bytes);
        showAheadLimit(bytes);
    });
    connect(aheadOn, &Switch::toggled, this, [this, aheadMetered, aheadLimit, aheadSize](bool on) {
        m_settings.setDownloadAhead(on);
        aheadMetered->setEnabled(on);
        aheadLimit->setEnabled(on);
        aheadSize->setEnabled(on && m_settings.downloadAheadMaxFileBytes() > 0);
    });

    auto *clearOld = new Switch(this);
    addRow(ahead, core::L(QStringLiteral("settings.clearOldBigFiles")), core::L(QStringLiteral("settings.clearOldBigFilesHint")), clearOld);
    auto *keepDays = choice(this);
    for (const int days : {7, 14, 30, 90})
        keepDays->addItem(core::Ln(QStringLiteral("settings.keepDays"), days), days);
    connect(keepDays, &QComboBox::currentIndexChanged, this, [this, keepDays] { m_settings.setBigFileKeepDays(keepDays->currentData().toInt()); });
    addRow(ahead, core::L(QStringLiteral("settings.bigFileKeepDays")), core::L(QStringLiteral("settings.bigFileKeepDaysHint")), keepDays);
    connect(clearOld, &Switch::toggled, this, [this](bool on) { m_settings.setClearOldBigFiles(on); });

    const int sounds = addSection(core::L(QStringLiteral("settings.groupSounds")), core::L(QStringLiteral("settings.notifyHint")),
                                  QStringLiteral("volume-off"));
    auto *mentions = new Switch(this);
    connect(mentions, &Switch::toggled, this, [this](bool on) { m_settings.setNotifyMentions(on); });
    addRow(sounds, core::L(QStringLiteral("settings.notifyMentions")), QString(), mentions);
    auto *arrivals = new Switch(this);
    connect(arrivals, &Switch::toggled, this, [this](bool on) { m_settings.setNotifyArrivals(on); });
    addRow(sounds, core::L(QStringLiteral("settings.notifyArrivals")), QString(), arrivals);
    auto *tagsOn = new Switch(this);
    connect(tagsOn, &Switch::toggled, this, [this](bool on) { m_settings.setProducerTagsEnabled(on); });
    addRow(sounds, core::L(QStringLiteral("settings.producerTags")), core::L(QStringLiteral("settings.producerTagsHint")), tagsOn);
    auto *volume = new QSlider(Qt::Horizontal, this);
    volume->setRange(0, 100);
    volume->setFixedWidth(kControlWidth);
    connect(volume, &QSlider::valueChanged, this, [this](int value) { m_settings.setProducerTagVolume(value); });
    connect(tagsOn, &Switch::toggled, volume, &QWidget::setEnabled);
    addRow(sounds, core::L(QStringLiteral("settings.volume")), QString(), volume);
    auto *soundPreview = new ProducerTagPlayer(this);
    auto *soundButtons = new QWidget(this);
    auto *soundLine = new QHBoxLayout(soundButtons);
    soundLine->setContentsMargins(0, 0, 0, 0);
    soundLine->setSpacing(themeSpace(QStringLiteral("sm")));
    auto *removeSound = new PillButton(core::L(QStringLiteral("settings.soundRemove")), PillButton::Variant::Ghost, soundButtons);
    removeSound->setInkToken(QStringLiteral("color.action.discard"));
    auto *playSound = new PillButton(core::L(QStringLiteral("settings.soundPlay")), PillButton::Variant::Secondary, soundButtons);
    playSound->setIconName(QStringLiteral("play"));
    auto *chooseSound = new PillButton(core::L(QStringLiteral("settings.soundChoose")), PillButton::Variant::Secondary, soundButtons);
    soundLine->addWidget(removeSound);
    soundLine->addWidget(playSound);
    soundLine->addWidget(chooseSound);
    const auto showSound = [removeSound, playSound] {
        const bool has = !Profile::instance().soundTag().isEmpty();
        removeSound->setVisible(has);
        playSound->setVisible(has);
    };
    showSound();
    connect(chooseSound, &QPushButton::clicked, this, [this, showSound, soundPreview] {
        const QString file = QFileDialog::getOpenFileName(this, core::L(QStringLiteral("soundTag.chooseTitle")), QString(),
                                                          core::L(QStringLiteral("soundTag.filter"))
                                                              + QStringLiteral(" (*.wav *.mp3 *.ogg *.m4a *.flac)"));
        if (file.isEmpty())
            return;
        const QString problem = ProducerTagPlayer::problemWith(file);
        if (!problem.isEmpty()) {
            QMessageBox::information(this, core::L(QStringLiteral("soundTag.cantUseTitle")), core::L(problem));
            return;
        }
        soundPreview->stop();
        if (!Profile::instance().useSound(file))
            QMessageBox::information(this, core::L(QStringLiteral("soundTag.cantUseTitle")), core::L(QStringLiteral("soundTag.notSaved")));
        showSound();
    });
    connect(playSound, &QPushButton::clicked, this, [this, soundPreview] {
        soundPreview->preview(Profile::instance().soundTag(), m_settings.producerTagVolume());
    });
    connect(removeSound, &QPushButton::clicked, this, [showSound, soundPreview] {
        soundPreview->stop();
        Profile::instance().removeSound();
        showSound();
    });
    addRow(sounds, core::L(QStringLiteral("settings.soundLabel")), core::L(QStringLiteral("settings.soundHint")), soundButtons);

    const int tagLists = addSection(core::L(QStringLiteral("settings.groupTags")), QString(), QStringLiteral("tag"));
    // Conventions and tags each have a row and an editor of their own; saving one leaves the other as it was.
    const auto listsRow = [this, tagLists](TagListsDialog::List list, const QString &iconName, const QString &label, const QString &hint) {
        auto *edit = new PillButton(core::L(QStringLiteral("settings.editTagsButton")), PillButton::Variant::Secondary, this);
        edit->setIconName(iconName);
        connect(edit, &QPushButton::clicked, this, [this, list] {
            const QByteArray central = m_settings.centralTagLists();
            TagListsDialog dialog(TagListsDialog::Scope::Central, list,
                                  core::ProjectConfig::conventions(central).value_or(core::SnapshotTags::defaults()),
                                  core::ProjectConfig::tags(central).value_or(core::SnapshotTags::defaultTags()), this);
            if (dialog.exec() == QDialog::Accepted)
                m_settings.setCentralTagLists(core::ProjectConfig::withTags(core::ProjectConfig::withConventions(central, dialog.conventions()),
                                                                            dialog.tags()));
        });
        addRow(tagLists, label, hint, edit);
    };
    listsRow(TagListsDialog::List::Conventions, QStringLiteral("rename"), core::L(QStringLiteral("settings.editConventionsLabel")),
             core::L(QStringLiteral("settings.editConventionsHint")));
    listsRow(TagListsDialog::List::Tags, QStringLiteral("tag"), core::L(QStringLiteral("settings.editTagsLabel")),
             core::L(QStringLiteral("settings.editTagsHint")));

    const int advancedSection = addSection(core::L(QStringLiteral("settings.advanced")), QString(), QStringLiteral("console"));
    const int advancedZone = addZone(advancedSection, core::L(QStringLiteral("settings.advancedZone")), QStringLiteral("color.action.advanced"));
    auto *advanced = new Switch(this);
    addRow(advancedZone, core::L(QStringLiteral("settings.advancedMode")), core::L(QStringLiteral("settings.advancedModeHint")), advanced);
    auto *wording = choice(this);
    wording->addItem(core::L(QStringLiteral("settings.giteaseWords")), false);
    wording->addItem(core::L(QStringLiteral("settings.gitWords")), true);
    addRow(advancedZone, core::L(QStringLiteral("settings.wording")), core::L(QStringLiteral("settings.wordingHint")), wording, true);
    auto *echo = new Switch(this);
    addRow(advancedZone, core::L(QStringLiteral("consoleView.echoCommands")), core::L(QStringLiteral("consoleView.echoCommandsHint")), echo,
           true);

    const int dangerZone = addZone(advancedSection, core::L(QStringLiteral("settings.dangerZone")), QStringLiteral("color.action.discard"));
    auto *resetProgram = new PillButton(core::L(QStringLiteral("settings.resetProgramMore")), PillButton::Variant::Secondary, this);
    resetProgram->setIconName(QStringLiteral("undo"));
    connect(resetProgram, &QPushButton::clicked, this, &SettingsDialog::confirmResetProgram);
    addRow(dangerZone, core::L(QStringLiteral("settings.resetProgram")), core::L(QStringLiteral("settings.resetProgramHint")),
           resetProgram, true);

    connect(advanced, &Switch::toggled, this, [this](bool on) {
        m_settings.setAdvancedMode(on);
        applyFilter();
        emit advancedModeChanged(on);
        emit wordingChanged();
    });
    connect(wording, &QComboBox::currentIndexChanged, this, [this, wording] {
        m_settings.setGitWording(wording->currentData().toBool());
        emit wordingChanged();
    });
    connect(echo, &Switch::toggled, this, [this](bool on) { m_settings.setEchoCommands(on); });

    m_reload = [this, theme, listThemes, motion, keep, space, advanced, wording, echo, tagsOn, volume, mentions, arrivals, language, askLineUp,
                aheadOn, aheadMetered, aheadLimit, aheadSize, showAheadLimit, clearOld, keepDays] {
        const QSignalBlocker blockLanguage(language);
        const QSignalBlocker blockMentions(mentions);
        const QSignalBlocker blockArrivals(arrivals);
        const QSignalBlocker blockTags(tagsOn);
        const QSignalBlocker blockVolume(volume);
        const QSignalBlocker blockTheme(theme);
        const QSignalBlocker blockMotion(motion);
        const QSignalBlocker blockKeep(keep);
        const QSignalBlocker blockSpace(space);
        const QSignalBlocker blockAskLineUp(askLineUp);
        const QSignalBlocker blockAdvanced(advanced);
        const QSignalBlocker blockWording(wording);
        const QSignalBlocker blockEcho(echo);
        language->setCurrentIndex(std::max(0, language->findData(m_settings.language())));
        mentions->setChecked(m_settings.notifyMentions());
        arrivals->setChecked(m_settings.notifyArrivals());
        tagsOn->setChecked(m_settings.producerTagsEnabled());
        volume->setValue(m_settings.producerTagVolume());
        volume->setEnabled(m_settings.producerTagsEnabled());
        listThemes();
        motion->setCurrentIndex(motion->findData(int(m_settings.animationMode())));
        keep->setValue(m_settings.backupKeepCount());
        int chosenSpace = space->findData(m_settings.backupMaxBytes());
        if (chosenSpace < 0) {
            space->addItem(QLocale().formattedDataSize(m_settings.backupMaxBytes(), 1, QLocale::DataSizeTraditionalFormat),
                           m_settings.backupMaxBytes());
            chosenSpace = space->count() - 1;
        }
        space->setCurrentIndex(chosenSpace);
        askLineUp->setChecked(m_settings.askBeforeLineUpUpload());
        {
            const QSignalBlocker blockAhead(aheadOn);
            const QSignalBlocker blockMetered(aheadMetered);
            aheadOn->setChecked(m_settings.downloadAhead());
            aheadMetered->setChecked(m_settings.downloadAheadOnMetered());
            showAheadLimit(m_settings.downloadAheadMaxFileBytes());
            aheadMetered->setEnabled(m_settings.downloadAhead());
            aheadLimit->setEnabled(m_settings.downloadAhead());
            aheadSize->setEnabled(m_settings.downloadAhead() && m_settings.downloadAheadMaxFileBytes() > 0);
            const QSignalBlocker blockClear(clearOld);
            const QSignalBlocker blockKeepDays(keepDays);
            clearOld->setChecked(m_settings.clearOldBigFiles());
            int chosenDays = keepDays->findData(m_settings.bigFileKeepDays());
            if (chosenDays < 0) {
                keepDays->addItem(core::Ln(QStringLiteral("settings.keepDays"), m_settings.bigFileKeepDays()), m_settings.bigFileKeepDays());
                chosenDays = keepDays->count() - 1;
            }
            keepDays->setCurrentIndex(chosenDays);
        }
        advanced->setChecked(m_settings.advancedMode());
        wording->setCurrentIndex(m_settings.gitWording() ? 1 : 0);
        echo->setChecked(m_settings.echoCommands());
    };
    m_reload();

    pageLayout->addWidget(m_nothingFound);
    pageLayout->addStretch();
    m_scroll->setWidget(m_page);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    m_nav->setCompact(true);
    m_nav->setAccessibleName(core::L(QStringLiteral("settings.groups")));
    m_nav->setCurrentIndex(0);
    connect(m_nav, &RailNav::currentChanged, this, [this] {
        applyFilter();
        m_scroll->verticalScrollBar()->setValue(0);
    });
    connect(m_search, &SearchField::searchChanged, this, &SettingsDialog::applyFilter);

    auto *reset = new PillButton(core::L(QStringLiteral("settings.resetAllMore")), PillButton::Variant::Ghost, this);
    reset->setIconName(QStringLiteral("undo"));
    reset->setInkToken(QStringLiteral("color.action.discard"));
    reset->setToolTip(core::L(QStringLiteral("settings.resetAllHint")));
    connect(reset, &QPushButton::clicked, this, &SettingsDialog::confirmReset);

    auto *sidebar = new PanelSurface(QStringLiteral("color.bg.panel"), Qt::RightEdge, this);
    sidebar->setFixedWidth(kSidebarWidth);
    auto *sideLayout = new QVBoxLayout(sidebar);
    sideLayout->setContentsMargins(gutter, gutter, gutter, gutter);
    sideLayout->setSpacing(themeSpace(QStringLiteral("md")));
    sideLayout->addWidget(m_search);
    sideLayout->addWidget(m_nav);
    sideLayout->addStretch(1);
    sideLayout->addWidget(reset, 0, Qt::AlignLeft);

    auto *close = new PillButton(core::L(QStringLiteral("settings.close")), PillButton::Variant::Primary, this);
    close->setDefault(true);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    auto *footer = new QHBoxLayout;
    footer->setContentsMargins(gutter, gutter, gutter, gutter);
    footer->addStretch(1);
    footer->addWidget(close);

    auto *content = new QVBoxLayout;
    content->setContentsMargins(0, 0, 0, 0);
    content->addWidget(m_scroll, 1);
    content->addLayout(footer);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(sidebar);
    layout->addLayout(content, 1);
    setMinimumSize(794, 500);
    resize(914, 600);
    applyFilter();
    m_search->setFocus();
}

int SettingsDialog::addSection(const QString &title, const QString &intro, const QString &iconName)
{
    auto *section = new QWidget(m_page);
    auto *layout = new QVBoxLayout(section);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    auto *heading = new QLabel(title, section);
    QFont headingFont = themeFont(QStringLiteral("hero"));
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);
    if (!intro.isEmpty())
        layout->addWidget(mutedLabel(intro, QStringLiteral("md"), section));
    layout->addSpacing(themeSpace(QStringLiteral("xs")));
    auto *card = new SettingsCard(section);
    auto *rows = new QVBoxLayout(card);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(0);
    layout->addWidget(card);
    static_cast<QVBoxLayout *>(m_page->layout())->addWidget(section);
    m_sections.append({section, card, rows, m_nav->addTab(title, intro, iconName), QString(), title});
    return int(m_sections.size() - 1);
}

int SettingsDialog::addZone(int section, const QString &title, const QString &inkToken)
{
    const Section &parent = m_sections.at(section);
    auto *zone = new QWidget(parent.widget);
    auto *layout = new QVBoxLayout(zone);
    layout->setContentsMargins(0, themeSpace(QStringLiteral("md")), 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    auto *heading = new QLabel(title, zone);
    QFont headingFont = themeFont(QStringLiteral("title"));
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);
    auto *card = new SettingsCard(zone);
    card->setOutlineToken(inkToken);
    auto *rows = new QVBoxLayout(card);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(0);
    layout->addWidget(card);
    parent.widget->layout()->addWidget(zone);
    m_sections.append({zone, card, rows, parent.nav, inkToken, parent.title + QLatin1Char(' ') + title});
    return int(m_sections.size() - 1);
}

void SettingsDialog::addRow(int section, const QString &label, const QString &hint, QWidget *control, bool advancedOnly)
{
    const Section &into = m_sections.at(section);
    if (!into.inkToken.isEmpty()) {
        // A zone's controls carry its colour; the words beside them stay as they are.
        if (auto *button = qobject_cast<PillButton *>(control)) {
            button->setInkToken(into.inkToken);
        } else if (auto *toggle = qobject_cast<Switch *>(control)) {
            toggle->setOnToken(into.inkToken);
        } else {
            QPalette palette = control->palette();
            palette.setColor(QPalette::ButtonText, themeColor(into.inkToken));
            palette.setColor(QPalette::Text, themeColor(into.inkToken));
            control->setPalette(palette);
        }
    }
    QWidget *row = makeSettingsRow(into.card, label, hint, control);
    into.rows->addWidget(row);
    m_rows.append({section, row, into.title + QLatin1Char(' ') + label + QLatin1Char(' ') + hint, advancedOnly});
}

void SettingsDialog::applyFilter()
{
    const QStringList terms = m_search->text().simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    const bool searching = !terms.isEmpty();
    const bool advanced = m_settings.advancedMode();
    const int current = m_nav->currentIndex();
    QList<int> shownIn(m_sections.size(), 0);
    QList<int> availableIn(m_sections.size(), 0);
    int shownRows = 0;
    for (const Row &row : std::as_const(m_rows)) {
        const bool allowed = !row.advancedOnly || advanced;
        const bool matches = std::all_of(terms.cbegin(), terms.cend(), [&row](const QString &term) {
            return row.words.contains(term, Qt::CaseInsensitive);
        });
        const bool shown = allowed && (searching ? matches : m_sections.at(row.section).nav == current);
        row.widget->setVisible(shown);
        availableIn[row.section] += allowed ? 1 : 0;
        if (shown) {
            ++shownIn[row.section];
            ++shownRows;
        }
    }
    // A section shows while any of its rows or its zones' rows do; its own card only with rows of its own.
    QList<int> shownUnder(m_nav->count(), 0);
    QList<int> availableUnder(m_nav->count(), 0);
    for (int i = 0; i < m_sections.size(); ++i) {
        shownUnder[m_sections.at(i).nav] += shownIn.at(i);
        availableUnder[m_sections.at(i).nav] += availableIn.at(i);
    }
    int visibleSections = 0;
    for (int i = 0; i < m_sections.size(); ++i) {
        const Section &section = m_sections.at(i);
        const bool zone = !section.inkToken.isEmpty();
        section.widget->setVisible(zone ? shownIn.at(i) > 0 : shownUnder.at(section.nav) > 0);
        section.card->setVisible(shownIn.at(i) > 0);
        section.card->update();
        if (!zone) {
            m_nav->setCardVisible(section.nav, availableUnder.at(section.nav) > 0);
            visibleSections += shownUnder.at(section.nav) > 0 ? 1 : 0;
        }
    }
    m_nothingFound->setVisible(visibleSections == 0);
    m_search->setMatchCount(searching ? shownRows : -1);
}

void SettingsDialog::confirmReset()
{
    QMessageBox box(QMessageBox::Question, core::L(QStringLiteral("settings.resetAllTitle")),
                    core::L(QStringLiteral("settings.resetAllQuestion")), QMessageBox::NoButton, this);
    box.setInformativeText(core::L(QStringLiteral("settings.resetAllKeeps")));
    QPushButton *confirm = box.addButton(core::L(QStringLiteral("settings.resetAll")), QMessageBox::DestructiveRole);
    QPushButton *cancel = box.addButton(core::L(QStringLiteral("settings.resetCancel")), QMessageBox::RejectRole);
    box.setDefaultButton(cancel);
    box.setEscapeButton(cancel);
    box.exec();
    if (box.clickedButton() != confirm)
        return;

    m_settings.resetPreferences();
    m_reload();
    applyFilter();
    emit themeModeChanged(m_settings.themeMode());
    emit animationModeChanged(m_settings.animationMode());
    emit advancedModeChanged(m_settings.advancedMode());
    emit wordingChanged();
}

void SettingsDialog::confirmResetProgram()
{
    QMessageBox box(QMessageBox::Warning, core::L(QStringLiteral("settings.resetProgramTitle")),
                    core::L(QStringLiteral("settings.resetProgramQuestion")), QMessageBox::NoButton, this);
    box.setInformativeText(core::L(QStringLiteral("settings.resetProgramLoses")));
    QPushButton *confirm = box.addButton(core::L(QStringLiteral("settings.resetProgramConfirm")), QMessageBox::DestructiveRole);
    QPushButton *cancel = box.addButton(core::L(QStringLiteral("settings.resetCancel")), QMessageBox::RejectRole);
    box.setDefaultButton(cancel);
    box.setEscapeButton(cancel);
    box.exec();
    if (box.clickedButton() != confirm)
        return;
    m_resetProgram = true;
    accept();
}

} // namespace gitease::ui
