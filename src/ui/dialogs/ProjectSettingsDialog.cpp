#include "ui/dialogs/ProjectSettingsDialog.h"

#include "core/fs/PathUtils.h"
#include "core/i18n/Localization.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/OperationFeedback.h"
#include "ui/components/Buttons.h"
#include "ui/components/PanelSurface.h"
#include "ui/components/SettingsParts.h"
#include "ui/dialogs/ErrorDialog.h"
#include "ui/shell/RailNav.h"
#include "ui/theme/Theme.h"

#include <QDialogButtonBox>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// The width of the list of pages on the left, as in Settings. A window size, not a token.
constexpr int kSidebarWidth = 230;

/// The key a rule's count is kept under: which list, which line.
QString ruleKey(const QString &listPath, int line)
{
    return listPath + QLatin1Char(':') + QString::number(line);
}

/// The project's top list of what to leave out, as it is on disk now.
QByteArray readTopList(const QString &root)
{
    QFile file(core::PathUtils::absolutePath(root, QStringLiteral(".gitignore")));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

ProjectSettingsDialog::ProjectSettingsDialog(core::IGitBackend &backend, bool advanced, Actions actions, QWidget *parent)
    : QDialog(parent)
    , m_backend(backend)
    , m_actions(std::move(actions))
    , m_nav(new RailNav(this))
    , m_pages(new QStackedWidget(this))
{
    setWindowTitle(core::L(QStringLiteral("projectSettings.windowTitle")));

    // ---- Files left out ----
    QVBoxLayout *leftOut = addPage(core::L(QStringLiteral("projectSettings.leftOutTitle")),
                                   core::L(QStringLiteral("projectSettings.leftOutIntro")), QStringLiteral("eye-off"));
    auto *addCard = new SettingsCard(this);
    auto *addRows = new QVBoxLayout(addCard);
    addRows->setContentsMargins(0, 0, 0, 0);
    m_newRule = new QLineEdit(addCard);
    m_newRule->setPlaceholderText(core::L(QStringLiteral("projectSettings.addPlaceholder")));
    m_newRule->setFont(themeMonoFont(QStringLiteral("md")));
    m_addRule = new PillButton(core::L(QStringLiteral("projectSettings.addButton")), PillButton::Variant::Secondary, addCard);
    m_addRule->setIconName(QStringLiteral("eye-off"));
    m_addRule->setEnabled(false);
    auto *addControl = new QWidget(addCard);
    auto *addLine = new QHBoxLayout(addControl);
    addLine->setContentsMargins(0, 0, 0, 0);
    addLine->setSpacing(themeSpace(QStringLiteral("sm")));
    addLine->addWidget(m_newRule, 1);
    addLine->addWidget(m_addRule);
    addControl->setMinimumWidth(320);
    addRows->addWidget(makeSettingsRow(addCard, core::L(QStringLiteral("projectSettings.addLabel")),
                                       core::L(QStringLiteral("projectSettings.addHint")), addControl));
    connect(m_newRule, &QLineEdit::textChanged, this, [this](const QString &text) { m_addRule->setEnabled(!text.trimmed().isEmpty()); });
    const auto addRule = [this] {
        const QString line = m_newRule->text().trimmed();
        if (line.isEmpty())
            return;
        m_newRule->clear();
        runListChange(m_backend.ignorePath(line, false));
    };
    connect(m_addRule, &QPushButton::clicked, this, addRule);
    connect(m_newRule, &QLineEdit::returnPressed, this, addRule);
    leftOut->addWidget(addCard);

    auto *rulesHeading = new QLabel(core::L(QStringLiteral("projectSettings.rulesHeading")), this);
    QFont headingFont = themeFont(QStringLiteral("lg"));
    headingFont.setBold(true);
    rulesHeading->setFont(headingFont);
    leftOut->addSpacing(themeSpace(QStringLiteral("sm")));
    leftOut->addWidget(rulesHeading);
    m_rules = new SettingsCard(this);
    m_rulesLayout = new QVBoxLayout(m_rules);
    m_rulesLayout->setContentsMargins(0, 0, 0, 0);
    m_rulesLayout->setSpacing(0);
    leftOut->addWidget(m_rules);
    if (advanced) {
        auto *asText = new PillButton(core::L(QStringLiteral("projectSettings.editAsText")), PillButton::Variant::Ghost, this);
        asText->setIconName(QStringLiteral("edit-file"));
        asText->setToolTip(core::L(QStringLiteral("projectSettings.editAsTextHint")));
        connect(asText, &QPushButton::clicked, this, &ProjectSettingsDialog::editAsText);
        leftOut->addWidget(asText, 0, Qt::AlignLeft);
    }

    // ---- Big files ----
    QVBoxLayout *bigFiles = addPage(core::L(QStringLiteral("projectSettings.bigFilesTitle")),
                                    core::L(QStringLiteral("projectSettings.bigFilesIntro")), QStringLiteral("big-file"));
    auto *bigCard = new SettingsCard(this);
    auto *bigRows = new QVBoxLayout(bigCard);
    bigRows->setContentsMargins(0, 0, 0, 0);
    auto *chooseKinds = new PillButton(core::L(QStringLiteral("projectSettings.bigFilesButton")), PillButton::Variant::Secondary, bigCard);
    connect(chooseKinds, &QPushButton::clicked, this, [this] {
        if (m_actions.bigFiles)
            m_actions.bigFiles();
    });
    bigRows->addWidget(makeSettingsRow(bigCard, core::L(QStringLiteral("projectSettings.bigFilesLabel")),
                                       core::L(QStringLiteral("projectSettings.bigFilesHint")), chooseKinds));
    bigFiles->addWidget(bigCard);

    // ---- Tags and conventions ----
    QVBoxLayout *tags = addPage(core::L(QStringLiteral("projectSettings.tagsTitle")),
                                core::L(QStringLiteral("projectSettings.tagsIntro")), QStringLiteral("tag"));
    auto *tagCard = new SettingsCard(this);
    auto *tagRows = new QVBoxLayout(tagCard);
    tagRows->setContentsMargins(0, 0, 0, 0);
    auto *editTags = new PillButton(core::L(QStringLiteral("projectSettings.tagsButton")), PillButton::Variant::Secondary, tagCard);
    editTags->setIconName(QStringLiteral("tag"));
    connect(editTags, &QPushButton::clicked, this, [this] {
        if (m_actions.tagLists)
            m_actions.tagLists();
    });
    tagRows->addWidget(makeSettingsRow(tagCard, core::L(QStringLiteral("projectSettings.tagsLabel")),
                                       core::L(QStringLiteral("projectSettings.tagsHint")), editTags));
    tags->addWidget(tagCard);

    // ---- Your sound tag ----
    QVBoxLayout *sound = addPage(core::L(QStringLiteral("projectSettings.soundTitle")),
                                 core::L(QStringLiteral("projectSettings.soundIntro")), QStringLiteral("volume-off"));
    auto *soundCard = new SettingsCard(this);
    auto *soundRows = new QVBoxLayout(soundCard);
    soundRows->setContentsMargins(0, 0, 0, 0);
    auto *soundButtons = new QWidget(soundCard);
    auto *soundLine = new QHBoxLayout(soundButtons);
    soundLine->setContentsMargins(0, 0, 0, 0);
    soundLine->setSpacing(themeSpace(QStringLiteral("sm")));
    auto *chooseSound = new PillButton(core::L(QStringLiteral("projectSettings.soundChoose")), PillButton::Variant::Secondary, soundButtons);
    m_removeSoundTag = new PillButton(core::L(QStringLiteral("projectSettings.soundRemove")), PillButton::Variant::Ghost, soundButtons);
    m_removeSoundTag->setInkToken(QStringLiteral("color.action.discard"));
    soundLine->addWidget(m_removeSoundTag);
    soundLine->addWidget(chooseSound);
    connect(chooseSound, &QPushButton::clicked, this, [this] {
        if (m_actions.chooseSoundTag)
            m_actions.chooseSoundTag();
        updateSoundTag();
    });
    connect(m_removeSoundTag, &QPushButton::clicked, this, [this] {
        if (m_actions.removeSoundTag)
            m_actions.removeSoundTag();
        m_removeSoundTag->hide();
    });
    soundRows->addWidget(makeSettingsRow(soundCard, core::L(QStringLiteral("projectSettings.soundLabel")),
                                         core::L(QStringLiteral("projectSettings.soundHint")), soundButtons));
    sound->addWidget(soundCard);
    updateSoundTag();

    // ---- The frame: pages on the left, the chosen one on the right, Close at the bottom ----
    const int gutter = themeSpace(QStringLiteral("lg"));
    m_nav->setCompact(true);
    m_nav->setAccessibleName(core::L(QStringLiteral("projectSettings.pages")));
    m_nav->setCurrentIndex(0);
    connect(m_nav, &RailNav::currentChanged, m_pages, &QStackedWidget::setCurrentIndex);
    auto *sidebar = new PanelSurface(QStringLiteral("color.bg.panel"), Qt::RightEdge, this);
    sidebar->setFixedWidth(kSidebarWidth);
    auto *sideLayout = new QVBoxLayout(sidebar);
    sideLayout->setContentsMargins(gutter, gutter, gutter, gutter);
    sideLayout->addWidget(m_nav);
    sideLayout->addStretch(1);

    auto *close = new PillButton(core::L(QStringLiteral("projectSettings.close")), PillButton::Variant::Primary, this);
    close->setDefault(false);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    auto *footer = new QHBoxLayout;
    footer->setContentsMargins(gutter, gutter, gutter, gutter);
    footer->addStretch(1);
    footer->addWidget(close);
    auto *content = new QVBoxLayout;
    content->setContentsMargins(0, 0, 0, 0);
    content->addWidget(m_pages, 1);
    content->addLayout(footer);
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(sidebar);
    layout->addLayout(content, 1);
    setMinimumSize(760, 500);
    resize(900, 620);

    reloadRules();
}

QVBoxLayout *ProjectSettingsDialog::addPage(const QString &title, const QString &intro, const QString &iconName)
{
    auto *scroll = new QScrollArea(m_pages);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *page = new QWidget(scroll);
    auto *layout = new QVBoxLayout(page);
    const int gutter = themeSpace(QStringLiteral("lg"));
    layout->setContentsMargins(gutter, gutter, gutter, gutter);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    auto *heading = new QLabel(title, page);
    QFont headingFont = themeFont(QStringLiteral("hero"));
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);
    layout->addWidget(mutedLabel(intro, QStringLiteral("md"), page));
    layout->addSpacing(themeSpace(QStringLiteral("xs")));
    auto *content = new QVBoxLayout;
    content->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addLayout(content);
    layout->addStretch(1);
    scroll->setWidget(page);
    m_pages->addWidget(scroll);
    m_nav->addTab(title, intro, iconName);
    return content;
}

void ProjectSettingsDialog::reloadRules()
{
    const int request = ++m_reload;
    const QString root = m_backend.state()->root();
    QPointer<ProjectSettingsDialog> self(this);
    m_backend.loadLeftOut([self, request, root](const QList<core::LeftOutMatch> &matches) {
        if (self && request == self->m_reload)
            self->showRules(readTopList(root), matches);
    });
}

void ProjectSettingsDialog::showRules(const QByteArray &topList, const QList<core::LeftOutMatch> &matches)
{
    while (QLayoutItem *item = m_rulesLayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }

    QHash<QString, int> files;   // what each rule leaves out right now, files and whole folders apart
    QHash<QString, int> folders;
    QList<core::LeftOutMatch> otherLists; // rules in a folder's own list, one entry per rule
    QSet<QString> seenOther;
    for (const core::LeftOutMatch &match : matches) {
        const QString key = ruleKey(match.listPath, match.line);
        ++(match.path.endsWith(QLatin1Char('/')) ? folders : files)[key];
        if (match.listPath != QLatin1String(".gitignore") && core::IgnoreList::isProjectList(match.listPath) && !seenOther.contains(key)) {
            seenOther.insert(key);
            otherLists.append(match);
        }
    }

    const auto addRule = [this, &files, &folders](const QString &listPath, int line, const QString &pattern, bool byGitEase, bool exception) {
        auto *remove = new PillButton(core::L(QStringLiteral("projectSettings.removeRule")), PillButton::Variant::Ghost, m_rules);
        remove->setIconName(QStringLiteral("close"));
        remove->setInkToken(QStringLiteral("color.action.discard"));
        connect(remove, &QPushButton::clicked, this, [this, listPath, line, pattern] {
            runListChange(m_backend.removeLeaveOutRule(listPath, line, pattern));
        });
        QStringList about;
        const int fileCount = files.value(ruleKey(listPath, line));
        const int folderCount = folders.value(ruleKey(listPath, line));
        QStringList what;
        if (fileCount > 0)
            what << core::Ln(QStringLiteral("projectSettings.ruleFiles"), fileCount, {{QStringLiteral("count"), fileCount}});
        if (folderCount > 0)
            what << core::Ln(QStringLiteral("projectSettings.ruleFolders"), folderCount, {{QStringLiteral("count"), folderCount}});
        if (exception)
            about << core::L(QStringLiteral("projectSettings.ruleException"));
        else if (what.isEmpty())
            about << core::L(QStringLiteral("projectSettings.ruleNone"));
        else
            about << core::L(QStringLiteral("projectSettings.ruleCount"),
                             {{QStringLiteral("what"), what.size() == 1 ? what.constFirst()
                                                                       : core::L(QStringLiteral("projectSettings.ruleBoth"),
                                                                                 {{QStringLiteral("files"), what.at(0)}, {QStringLiteral("folders"), what.at(1)}})}});
        about << core::L(byGitEase ? QStringLiteral("projectSettings.ruleByGitEase") : QStringLiteral("projectSettings.ruleByHand"));
        if (listPath != QLatin1String(".gitignore"))
            about << core::L(QStringLiteral("projectSettings.ruleInList"), {{QStringLiteral("list"), listPath}});
        QWidget *row = makeSettingsRow(m_rules, pattern, about.join(QStringLiteral(" · ")), remove);
        remove->setAccessibleName(core::L(QStringLiteral("projectSettings.removeRuleNamed"), {{QStringLiteral("rule"), pattern}}));
        remove->setToolTip(core::L(QStringLiteral("projectSettings.removeRuleHint")));
        if (auto *name = row->findChild<QLabel *>())
            name->setFont(themeMonoFont(QStringLiteral("md")));
        m_rulesLayout->addWidget(row);
    };

    const QList<core::IgnoreRule> rules = core::IgnoreList::rulesOf(topList);
    for (const core::IgnoreRule &rule : rules)
        addRule(QStringLiteral(".gitignore"), rule.line, rule.pattern, rule.byGitEase, rule.exception);
    for (const core::LeftOutMatch &match : std::as_const(otherLists))
        addRule(match.listPath, match.line, match.pattern, false, match.pattern.startsWith(QLatin1Char('!')));

    if (rules.isEmpty() && otherLists.isEmpty()) {
        auto *nothing = mutedLabel(core::L(QStringLiteral("projectSettings.noRules")), QStringLiteral("md"), m_rules);
        const int padding = themeSpace(QStringLiteral("lg"));
        nothing->setContentsMargins(padding, padding, padding, padding);
        m_rulesLayout->addWidget(nothing);
    }
    m_rules->update();
}

void ProjectSettingsDialog::runListChange(core::GitOperation *operation)
{
    setEnabled(false);
    onFinished(this, operation, [this] {
        setEnabled(true);
        reloadRules();
    }, [this](const core::UserFacingError &error) {
        setEnabled(true);
        if (error.isError())
            ErrorDialog::showError(error, this);
        reloadRules();
    });
}

void ProjectSettingsDialog::editAsText()
{
    QDialog dialog(this);
    dialog.setWindowTitle(core::L(QStringLiteral("projectSettings.textTitle")));
    auto *intro = mutedLabel(core::L(QStringLiteral("projectSettings.textIntro")), QStringLiteral("md"), &dialog);
    auto *text = new QPlainTextEdit(&dialog);
    text->setFont(themeMonoFont(QStringLiteral("md")));
    text->setPlainText(QString::fromUtf8(readTopList(m_backend.state()->root())));
    auto *buttons = new QDialogButtonBox(&dialog);
    QPushButton *save = buttons->addButton(core::L(QStringLiteral("projectSettings.textSave")), QDialogButtonBox::AcceptRole);
    buttons->addButton(core::L(QStringLiteral("projectSettings.textCancel")), QDialogButtonBox::RejectRole);
    save->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto *layout = new QVBoxLayout(&dialog);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addWidget(intro);
    layout->addWidget(text, 1);
    layout->addWidget(buttons);
    dialog.resize(560, 440);
    if (dialog.exec() != QDialog::Accepted)
        return;
    QString contents = text->toPlainText();
    if (!contents.isEmpty() && !contents.endsWith(QLatin1Char('\n')))
        contents += QLatin1Char('\n');
    runListChange(m_backend.saveLeaveOutList(contents.toUtf8()));
}

void ProjectSettingsDialog::updateSoundTag()
{
    m_removeSoundTag->setVisible(m_actions.hasSoundTag && m_actions.hasSoundTag());
}

} // namespace gitease::ui
