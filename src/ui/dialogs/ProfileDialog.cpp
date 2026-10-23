#include "ui/dialogs/ProfileDialog.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/Paint.h"
#include "ui/components/SettingsParts.h"
#include "ui/dialogs/ConnectServerDialog.h"
#include "ui/components/PictureEditor.h"
#include "ui/dialogs/PictureDialog.h"
#include "ui/dialogs/SignInDialog.h"
#include "ui/online/Connections.h"
#include "ui/online/HostSession.h"
#include "ui/shell/Profile.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QComboBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>
#include <utility>

namespace gitease::ui {
namespace {

/// Whether `email` has the shape of an address: something, an @, and a dotted name after it.
bool looksLikeEmail(const QString &email)
{
    const qsizetype at = email.indexOf(QLatin1Char('@'));
    return at > 0 && email.indexOf(QLatin1Char('.'), at) > at + 1 && !email.endsWith(QLatin1Char('.'))
           && !email.contains(QLatin1Char(' '));
}

/// Where a profile keeps the connection to `host`: "github", or "gitlab/<host>".
QString sourceOf(const core::Host &host)
{
    return host.settingsKey();
}

/// The name and email an account gives, as Profile::connectGitHub / connectGitLab keep them.
std::pair<QString, QString> identityOf(const core::HostAccount &user)
{
    return {user.name.isEmpty() ? user.login : user.name, user.email.isEmpty() ? user.noReplyEmail() : user.email};
}

/// The GitLabs among `hosts`, leaving plain Git servers out.
QList<core::Host> onlyGitLabs(QList<core::Host> hosts)
{
    hosts.removeIf([](const core::Host &host) { return host.kind() != core::HostKind::GitLab; });
    return hosts;
}

/// A small row of buttons for a connection row.
QWidget *buttonRow(QWidget *parent)
{
    auto *buttons = new QWidget(parent);
    auto *line = new QHBoxLayout(buttons);
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(themeSpace(QStringLiteral("xs")));
    return buttons;
}

/// Adds a pill button with an icon and a tooltip to `buttons` (made by buttonRow).
PillButton *addPill(QWidget *buttons, const QString &key, const QString &hintKey, const QString &icon, PillButton::Variant variant,
                    const QVariantMap &values = {})
{
    auto *button = new PillButton(core::L(key, values), variant, buttons);
    button->setIconName(icon);
    button->setToolTip(core::L(hintKey, values));
    buttons->layout()->addWidget(button);
    return button;
}

/// What a connection row says about the account: signed in, signed out, or none.
QString accountState(const QString &login, bool signedIn)
{
    if (login.isEmpty())
        return core::L(QStringLiteral("profiles.gitHubNone"));
    return core::L(signedIn ? QStringLiteral("profiles.gitHubSignedIn") : QStringLiteral("profiles.gitHubSignedOut"),
                   {{QStringLiteral("account"), login}});
}

} // namespace

ProfileDialog::ProfileDialog(HostSession &session, const QString &profileId, QWidget *parent)
    : QDialog(parent)
    , m_session(session)
    , m_id(profileId)
    , m_picture(new PictureEditor(this))
    , m_kind(new QComboBox(this))
    , m_label(new QLineEdit(this))
    , m_name(new QLineEdit(this))
    , m_email(new QLineEdit(this))
    , m_problem(new QLabel(this))
{
    const Profile &profile = Profile::instance();
    setWindowTitle(core::L(isNew() ? QStringLiteral("profiles.newTitle") : QStringLiteral("profile.windowTitle")));
    const app::ProfileRecord record = isNew() ? app::ProfileRecord{} : profile.typedRecord(m_id);
    m_savedKind = isNew() ? core::ProfileKind::Workspace : profile.kindOf(m_id);
    m_savedPictureSource = isNew() ? QStringLiteral("none") : profile.pictureSourceOf(m_id);
    if (m_savedPictureSource == QLatin1String("custom")) {
        m_ownImage = profile.pictureOf(m_id);
        m_ownGif = profile.pictureGifOf(m_id);
    }
    const int gutter = themeSpace(QStringLiteral("lg"));
    constexpr int kFieldWidth = 300;

    // ---- The picture (changed by hovering it), with the name and email centred beside it ----
    m_picture->setObjectName(QStringLiteral("profilePicture"));
    m_picture->onEdit = [this] { editPicture(); };
    m_heading = new QLabel(this);
    QFont headingFont = themeFont(QStringLiteral("hero"));
    headingFont.setBold(true);
    m_heading->setFont(headingFont);
    m_subheading = mutedLabel(QString(), QStringLiteral("md"), this);
    auto *who = new QVBoxLayout;
    who->setSpacing(themeSpace(QStringLiteral("xs")));
    who->addStretch(1);
    who->addWidget(m_heading);
    who->addWidget(m_subheading);
    who->addStretch(1);
    auto *header = new QHBoxLayout;
    header->setSpacing(themeSpace(QStringLiteral("lg")));
    header->addWidget(m_picture, 0, Qt::AlignVCenter);
    header->addLayout(who, 1);

    // ---- Profile: its kind, what it's called and who its snapshots are from ----
    m_kind->addItem(themeIcon(QStringLiteral("account")), core::L(QStringLiteral("profiles.kindWorkspace")),
                    core::profileKindName(core::ProfileKind::Workspace));
    m_kind->addItem(themeIcon(QStringLiteral("github")), core::L(QStringLiteral("profiles.kindGitHub")), core::profileKindName(core::ProfileKind::GitHub));
    m_kind->addItem(themeIcon(QStringLiteral("gitlab")), core::L(QStringLiteral("profiles.kindGitLab")), core::profileKindName(core::ProfileKind::GitLab));
    m_kind->setItemData(0, core::L(QStringLiteral("profiles.kindWorkspaceHint")), Qt::ToolTipRole);
    m_kind->setItemData(1, core::L(QStringLiteral("profiles.kindGitHubHint")), Qt::ToolTipRole);
    m_kind->setItemData(2, core::L(QStringLiteral("profiles.kindGitLabHint")), Qt::ToolTipRole);
    m_kind->setCurrentIndex(std::max(0, m_kind->findData(core::profileKindName(m_savedKind))));
    connect(m_kind, &QComboBox::currentIndexChanged, this, &ProfileDialog::kindChosen);

    m_label->setText(record.label);
    m_name->setText(isActive() && record.name.isEmpty() ? profile.name() : record.name);
    m_email->setText(isActive() && record.email.isEmpty() ? profile.email() : record.email);
    m_label->setPlaceholderText(core::L(QStringLiteral("profiles.labelPlaceholder")));
    m_name->setPlaceholderText(core::L(QStringLiteral("profile.namePlaceholder")));
    m_email->setPlaceholderText(core::L(QStringLiteral("profile.emailPlaceholder")));
    for (QLineEdit *field : {m_label, m_name, m_email})
        connect(field, &QLineEdit::textChanged, this, &ProfileDialog::refresh);
    for (QWidget *field : {static_cast<QWidget *>(m_kind), static_cast<QWidget *>(m_label), static_cast<QWidget *>(m_name),
                           static_cast<QWidget *>(m_email)})
        field->setFixedWidth(kFieldWidth);
    m_fromAccount = new QLabel(this);
    m_fromAccount->setWordWrap(true);
    m_fromAccount->setFixedWidth(kFieldWidth);

    auto *page = new QWidget(this);
    auto *sections = new QVBoxLayout(page);
    sections->setContentsMargins(gutter, gutter, gutter, gutter);
    sections->setSpacing(themeSpace(QStringLiteral("sm")));
    const auto addSection = [page, sections](const QString &title) {
        auto *heading = new QLabel(title, page);
        QFont font = themeFont(QStringLiteral("md"));
        font.setBold(true);
        heading->setFont(font);
        sections->addSpacing(themeSpace(QStringLiteral("md")));
        sections->addWidget(heading);
        auto *card = new SettingsCard(page);
        auto *rows = new QVBoxLayout(card);
        rows->setContentsMargins(0, 0, 0, 0);
        rows->setSpacing(0);
        sections->addWidget(card);
        return std::tuple{heading, card, rows};
    };
    sections->addLayout(header);
    sections->addWidget(mutedLabel(core::L(isNew() ? QStringLiteral("profiles.newIntro") : QStringLiteral("profile.intro")),
                                   QStringLiteral("sm"), page));

    auto [aboutTitle, aboutCard, aboutRows] = addSection(core::L(QStringLiteral("profiles.aboutSection")));
    Q_UNUSED(aboutTitle)
    aboutRows->addWidget(makeSettingsRow(aboutCard, core::L(QStringLiteral("profiles.kind")), core::L(QStringLiteral("profiles.kindHint")), m_kind));
    aboutRows->addWidget(makeSettingsRow(aboutCard, core::L(QStringLiteral("profiles.label")), core::L(QStringLiteral("profiles.labelHint")), m_label));
    m_nameRow = makeSettingsRow(aboutCard, core::L(QStringLiteral("profile.name")), QString(), m_name);
    m_emailRow = makeSettingsRow(aboutCard, core::L(QStringLiteral("profile.email")), core::L(QStringLiteral("profile.emailHint")), m_email);
    m_fromAccountRow = makeSettingsRow(aboutCard, core::L(QStringLiteral("profiles.fromAccount")), QString(), m_fromAccount);
    aboutRows->addWidget(m_nameRow);
    aboutRows->addWidget(m_emailRow);
    aboutRows->addWidget(m_fromAccountRow);

    // ---- Connections: the accounts this profile signs in to (only its one, for a GitHub or GitLab profile) ----
    auto [connectionsTitle, connectionsCard, connectionRows] = addSection(core::L(QStringLiteral("profiles.connections")));
    m_connectionsTitle = connectionsTitle;
    m_connectionsCard = connectionsCard;
    m_connections = connectionRows;
    connect(&m_session, &HostSession::changed, this, &ProfileDialog::updateConnections);
    connect(&Profile::instance(), &Profile::profilesChanged, this, &ProfileDialog::updateConnections);
    connect(&Profile::instance().connections(), &Connections::changed, this, &ProfileDialog::updateConnections);
    connect(&Profile::instance(), &Profile::changed, this, &ProfileDialog::refresh);

    // ---- Delete: a profile not in use, after asking ----
    if (!isNew()) {
        auto [dangerTitle, dangerCard, dangerRows] = addSection(core::L(QStringLiteral("profiles.dangerSection")));
        Q_UNUSED(dangerTitle)
        dangerCard->setOutlineToken(QStringLiteral("color.action.discard"));
        auto *deleteButton = new PillButton(core::L(QStringLiteral("profiles.deleteButton")), PillButton::Variant::Secondary, dangerCard);
        deleteButton->setInkToken(QStringLiteral("color.action.discard"));
        const QString hint = core::L(isActive() ? QStringLiteral("profiles.cantDeleteActive") : QStringLiteral("profiles.deleteHint"));
        dangerRows->addWidget(makeSettingsRow(dangerCard, core::L(QStringLiteral("profiles.deleteLabel")), hint, deleteButton));
        deleteButton->setEnabled(!isActive());
        connect(deleteButton, &QPushButton::clicked, this, &ProfileDialog::confirmDelete);
    }
    sections->addStretch(1);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(page);

    QPalette problemPalette = m_problem->palette();
    problemPalette.setColor(QPalette::WindowText, themeColor(QStringLiteral("color.state.conflict")));
    m_problem->setPalette(problemPalette);
    m_problem->setWordWrap(true);
    m_problem->hide();

    auto *cancel = new PillButton(core::L(QStringLiteral("profiles.cancel")), PillButton::Variant::Secondary, this);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    auto *save = new PillButton(core::L(isNew() ? QStringLiteral("profiles.create") : QStringLiteral("profile.save")), PillButton::Variant::Primary, this);
    save->setDefault(true);
    connect(save, &QPushButton::clicked, this, &ProfileDialog::accept);
    m_save = save;
    auto *footer = new QHBoxLayout;
    footer->setContentsMargins(gutter, themeSpace(QStringLiteral("sm")), gutter, gutter);
    footer->setSpacing(themeSpace(QStringLiteral("sm")));
    footer->addWidget(m_problem, 1);
    footer->addStretch(1);
    footer->addWidget(cancel);
    footer->addWidget(save);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(scroll, 1);
    layout->addLayout(footer);
    setMinimumSize(640, 520);
    resize(720, isNew() ? 640 : 700);

    if (isActive())
        m_session.ensureDetails(); // signed in but the account's details never came: ask again
    updateConnections();
}

bool ProfileDialog::isActive() const
{
    const Profile &profile = Profile::instance();
    return !isNew() && (!profile.hasProfiles() || m_id == profile.activeId());
}

core::ProfileKind ProfileDialog::kind() const
{
    return core::profileKindFromName(m_kind->currentData().toString());
}

void ProfileDialog::kindChosen()
{
    m_problem->hide();
    // A Workspace made from a single account starts as that account: its name, email and picture
    // become the Workspace's own, to change from here on.
    if (kind() == core::ProfileKind::Workspace) {
        QStringList accounts{QStringLiteral("github")};
        for (const core::Host &host : gitLabsHeld())
            accounts.append(sourceOf(host));
        for (const QString &from : accounts) {
            const auto [name, email] = sourceIdentity(from);
            if (name.isEmpty())
                continue;
            if (m_name->text().trimmed().isEmpty())
                m_name->setText(name);
            if (m_email->text().trimmed().isEmpty())
                m_email->setText(email);
            if (m_ownImage.isNull() && !sourcePicture(from).isNull()) {
                m_ownImage = sourcePicture(from);
                m_ownGif = {};
                m_ownImageChanged = true;
            }
            break;
        }
    }
    updateConnections();
}

void ProfileDialog::refresh()
{
    const bool workspace = kind() == core::ProfileKind::Workspace;
    m_nameRow->setVisible(workspace);
    m_emailRow->setVisible(workspace);
    m_fromAccountRow->setVisible(!workspace);
    m_connectionsTitle->setText(core::L(workspace ? QStringLiteral("profiles.connections") : QStringLiteral("profiles.account")));

    const QString single = singleSource();
    QString name = m_name->text().trimmed();
    QString email = m_email->text().trimmed();
    QPixmap preview = m_ownImage;
    if (!workspace) {
        std::tie(name, email) = sourceIdentity(single);
        preview = sourcePicture(single);
        const QString site = kind() == core::ProfileKind::GitHub ? QStringLiteral("GitHub") : QStringLiteral("GitLab");
        m_fromAccount->setText(single.isEmpty() ? core::L(QStringLiteral("profiles.fromAccountNone"), {{QStringLiteral("host"), site}})
                                                : core::L(QStringLiteral("profiles.fromAccountIs"),
                                                          {{QStringLiteral("name"), name}, {QStringLiteral("email"), email}, {QStringLiteral("host"), site}}));
    }

    // A Workspace's own picture is changed here; the others' comes from their account. Drawn live, so a GIF moves.
    m_picture->show(name, email, preview, Theme::instance().size(QStringLiteral("avatar.profile"), 64), workspace);
    const QString label = m_label->text().trimmed();
    m_heading->setText(!label.isEmpty() ? label : !name.isEmpty() ? name : core::L(QStringLiteral("profiles.newTitle")));
    m_subheading->setText(!label.isEmpty() && !name.isEmpty() ? name + QStringLiteral(" · ") + email : email);
    m_subheading->setVisible(!m_subheading->text().isEmpty()); // a new profile: just its name, centred
}

void ProfileDialog::editPicture()
{
    PictureDialog dialog(m_ownImage, m_ownOriginal, m_ownGif, m_name->text().trimmed(), m_email->text().trimmed(), this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    m_ownImage = dialog.picture();
    m_ownOriginal = dialog.original();
    m_ownGif = dialog.gif();
    m_ownImageChanged = true;
    refresh();
}

void ProfileDialog::confirmDelete()
{
    const QString shown = m_heading->text();
    QMessageBox box(QMessageBox::Warning, core::L(QStringLiteral("profiles.deleteQuestion"), {{QStringLiteral("profile"), shown}}),
                    core::L(QStringLiteral("profiles.deleteBody")), QMessageBox::Cancel, this);
    QPushButton *remove = box.addButton(core::L(QStringLiteral("profiles.deleteConfirm")), QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() != remove)
        return;
    Profile::instance().removeProfile(m_id);
    QDialog::reject();
}

// ---- What this profile has ----

QList<core::Host> ProfileDialog::gitLabsHeld() const
{
    QList<core::Host> hosts;
    if (isNew()) {
        for (const PendingGitLab &gitLab : m_pendingGitLabs)
            hosts.append(gitLab.host);
    } else if (isActive()) {
        for (const HostSession *gitLab : Profile::instance().connections().gitLabs())
            hosts.append(gitLab->host());
    } else {
        hosts = Profile::instance().serversOf(m_id);
    }
    return hosts;
}

QString ProfileDialog::gitHubLogin(bool *signedIn) const
{
    const Profile &profile = Profile::instance();
    bool in = false;
    QString login;
    if (isActive()) {
        in = m_session.isSignedIn();
        login = in ? m_session.user().login : m_session.signedOutLogin();
    } else if (isNew()) {
        in = m_pending.isValid();
        login = m_pending.login;
    } else {
        in = profile.isGitHubSignedIn(m_id);
        login = profile.gitHubLoginOf(m_id);
    }
    if (signedIn)
        *signedIn = in;
    return login;
}

QString ProfileDialog::gitLabLogin(const core::Host &host, bool *signedIn) const
{
    bool in = false;
    QString login;
    if (isNew()) {
        for (const PendingGitLab &gitLab : m_pendingGitLabs) {
            if (gitLab.host.id() == host.id())
                login = gitLab.user.login;
        }
        in = !login.isEmpty();
    } else if (isActive()) {
        if (const HostSession *session = Profile::instance().connections().forHost(host.id())) {
            in = session->isSignedIn();
            login = in ? session->user().login : session->signedOutLogin();
        }
    } else {
        login = Profile::instance().gitLabLoginOf(m_id, host.id());
        in = !login.isEmpty();
    }
    if (signedIn)
        *signedIn = in;
    return login;
}

QString ProfileDialog::singleSource() const
{
    switch (kind()) {
    case core::ProfileKind::GitHub:
        return gitHubLogin().isEmpty() ? QString() : QStringLiteral("github");
    case core::ProfileKind::GitLab: {
        const QList<core::Host> held = onlyGitLabs(gitLabsHeld());
        return held.size() == 1 && !gitLabLogin(held.first()).isEmpty() ? sourceOf(held.first()) : QString();
    }
    case core::ProfileKind::Workspace:
        break;
    }
    return {};
}

std::pair<QString, QString> ProfileDialog::sourceIdentity(const QString &source) const
{
    if (source.isEmpty())
        return {};
    if (isNew()) {
        if (source == QLatin1String("github"))
            return m_pending.isValid() ? identityOf(m_pending) : std::pair<QString, QString>{};
        for (const PendingGitLab &gitLab : m_pendingGitLabs) {
            if (source == sourceOf(gitLab.host))
                return identityOf(gitLab.user);
        }
        return {};
    }
    return Profile::instance().connectionIdentity(m_id, source);
}

QPixmap ProfileDialog::sourcePicture(const QString &source) const
{
    if (source.isEmpty())
        return {};
    if (isNew())
        return m_pendingPictures.value(source);
    return Profile::instance().connectionPictureOf(m_id, source);
}

void ProfileDialog::fetchPendingPicture(const core::Host &host, const core::HostAccount &user, const QString &source)
{
    Profile::instance().fetchAccountPicture(host, user.avatarUrl, this, [this, source](const QPixmap &picture) {
        if (picture.isNull())
            return;
        m_pendingPictures.insert(source, picture);
        refresh();
    });
}

// ---- Connections ----

void ProfileDialog::updateConnections()
{
    if (!m_connections)
        return;
    while (QLayoutItem *item = m_connections->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    // A GitHub profile shows only GitHub, a GitLab profile only GitLab; a Workspace both. What the
    // other kind had stays listed until Save, so it can be seen going.
    const core::ProfileKind chosen = kind();
    if (chosen != core::ProfileKind::GitLab || !gitHubLogin().isEmpty())
        addGitHubRow();
    if (chosen != core::ProfileKind::GitHub || !gitLabsHeld().isEmpty())
        addGitLabRows();
    refresh();
}

void ProfileDialog::addGitHubRow()
{
    bool signedIn = false;
    const QString login = gitHubLogin(&signedIn);
    const bool allowed = kind() != core::ProfileKind::GitLab;
    QWidget *buttons = buttonRow(m_connectionsCard);
    if (!signedIn && allowed) {
        PillButton *connectButton = addPill(buttons, login.isEmpty() ? QStringLiteral("profiles.connectGitHub") : QStringLiteral("profiles.signInAgain"),
                                            QStringLiteral("profiles.connectHint"), QStringLiteral("github"), PillButton::Variant::Secondary);
        connect(connectButton, &QPushButton::clicked, this, &ProfileDialog::connectGitHub);
    } else if (signedIn && allowed) {
        PillButton *signOut = addPill(buttons, QStringLiteral("account.signOut"), QStringLiteral("profiles.signOutHint"), QStringLiteral("sign-out"),
                                      PillButton::Variant::Ghost);
        connect(signOut, &QPushButton::clicked, this, [this] {
            if (QMessageBox::question(this, core::L(QStringLiteral("account.signOutQuestion")),
                                      core::L(QStringLiteral("account.giteaseWontAbleSyncProjectsUntil")), QMessageBox::Yes | QMessageBox::No,
                                      QMessageBox::No) != QMessageBox::Yes)
                return;
            if (isNew())
                dropPending();
            else
                Profile::instance().signOutGitHub(m_id);
            updateConnections();
        });
    }
    if (!login.isEmpty()) {
        PillButton *remove = addPill(buttons, QStringLiteral("profiles.removeConnection"), QStringLiteral("profiles.removeConnectionHint"),
                                     QStringLiteral("close"), PillButton::Variant::Ghost);
        connect(remove, &QPushButton::clicked, this, [this] {
            if (QMessageBox::question(this, core::L(QStringLiteral("profiles.removeConnectionQuestion")), core::L(QStringLiteral("profiles.removeConnectionBody")),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            removeConnection(QStringLiteral("github"));
            updateConnections();
        });
    }
    const QString what = allowed ? accountState(login, signedIn) : core::L(QStringLiteral("profiles.goesOnSave"), {{QStringLiteral("account"), login}});
    m_connections->addWidget(makeSettingsRow(m_connectionsCard, QStringLiteral("GitHub"), what, buttons));
}

void ProfileDialog::addGitLabRows()
{
    const QList<core::Host> held = gitLabsHeld();
    const QList<core::Host> gitLabs = onlyGitLabs(held);
    const core::Host gitLabCom = core::Host::gitLab(QUrl(QStringLiteral("https://gitlab.com")), core::Host::gitLabComClientId());
    const bool workspace = kind() == core::ProfileKind::Workspace;
    // GitLab (gitlab.com) is the second row, under GitHub: connected straight away, like GitHub.
    const auto hasGitLabCom = std::any_of(held.cbegin(), held.cend(), [&gitLabCom](const core::Host &host) { return host.id() == gitLabCom.id(); });
    if (hasGitLabCom)
        addServerRow(gitLabCom, QStringLiteral("GitLab"), gitLabs.size());
    else if (workspace || (kind() == core::ProfileKind::GitLab && gitLabs.isEmpty()))
        addConnectRow(QStringLiteral("GitLab"), gitLabCom.id(), QStringLiteral("profiles.connectGitLab"), QStringLiteral("profiles.connectGitLabComHint"),
                      QStringLiteral("gitlab"), [this, gitLabCom] { connectHost(gitLabCom); });
    // Then the servers of their own, each named by its address so two never look like one account.
    for (const core::Host &host : held) {
        if (host.id() != gitLabCom.id())
            addServerRow(host, host.id(), gitLabs.size());
    }
    // A Workspace adds any server of its own; a GitLab profile its one GitLab while it has none.
    if (workspace)
        addConnectRow(core::L(QStringLiteral("profiles.serverRow")), core::L(QStringLiteral("profiles.serverRowHint")), QStringLiteral("profiles.connectServer"),
                      QStringLiteral("profiles.connectServerHint"), QStringLiteral("server"), [this] { connectServer(); });
    else if (kind() == core::ProfileKind::GitLab && gitLabs.isEmpty())
        addConnectRow(core::L(QStringLiteral("profiles.ownGitLabRow")), core::L(QStringLiteral("profiles.ownGitLabRowHint")),
                      QStringLiteral("profiles.connectServer"), QStringLiteral("profiles.connectOwnGitLabHint"), QStringLiteral("server"),
                      [this] { connectServer(); });
}

void ProfileDialog::addServerRow(const core::Host &host, const QString &title, qsizetype gitLabCount)
{
    // What the kind doesn't use stays listed until Save, so it can be seen going.
    const bool allowed = kind() == core::ProfileKind::Workspace || (kind() == core::ProfileKind::GitLab && host.kind() == core::HostKind::GitLab);
    bool signedIn = false;
    const QString login = gitLabLogin(host, &signedIn);
    const QVariantMap named{{QStringLiteral("host"), host.displayName()}};
    QWidget *buttons = buttonRow(m_connectionsCard);
    if (!signedIn && allowed && isActive()) {
        PillButton *signIn = addPill(buttons, QStringLiteral("profiles.signInAgain"), QStringLiteral("profiles.signInToHostHint"), host.iconName(),
                                     PillButton::Variant::Secondary, named);
        connect(signIn, &QPushButton::clicked, this, [this, id = host.id()] {
            if (HostSession *session = Profile::instance().connections().forHost(id))
                SignInDialog(*session, this).exec();
            updateConnections();
        });
    } else if (signedIn && allowed && isActive()) {
        PillButton *signOut = addPill(buttons, QStringLiteral("account.signOut"), QStringLiteral("profiles.signOutHint"), QStringLiteral("sign-out"),
                                      PillButton::Variant::Ghost);
        connect(signOut, &QPushButton::clicked, this, [this, id = host.id()] {
            if (QMessageBox::question(this, core::L(QStringLiteral("account.signOutQuestion")), core::L(QStringLiteral("account.giteaseWontAbleSyncProjectsUntil")),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            if (HostSession *session = Profile::instance().connections().forHost(id))
                session->signOut();
            updateConnections();
        });
    }
    PillButton *remove = addPill(buttons, QStringLiteral("profiles.removeConnection"), QStringLiteral("profiles.removeConnectionHint"), QStringLiteral("close"),
                                 PillButton::Variant::Ghost);
    connect(remove, &QPushButton::clicked, this, [this, source = sourceOf(host), named] {
        if (QMessageBox::question(this, core::L(QStringLiteral("profiles.removeHostQuestion"), named), core::L(QStringLiteral("profiles.removeHostBody"), named),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        removeConnection(source);
        updateConnections();
    });
    const QString what = !allowed ? core::L(QStringLiteral("profiles.goesOnSave"), {{QStringLiteral("account"), login}})
                         : gitLabCount > 1 && kind() == core::ProfileKind::GitLab ? core::L(QStringLiteral("profiles.keepOneGitLab"))
                                                                                  : accountState(login, signedIn);
    m_connections->addWidget(makeSettingsRow(m_connectionsCard, title, what, buttons));
}

void ProfileDialog::addConnectRow(const QString &title, const QString &hint, const QString &buttonKey, const QString &buttonHintKey, const QString &icon,
                                  std::function<void()> onClick)
{
    QWidget *buttons = buttonRow(m_connectionsCard);
    PillButton *connectButton = addPill(buttons, buttonKey, buttonHintKey, icon, PillButton::Variant::Secondary);
    connect(connectButton, &QPushButton::clicked, this, std::move(onClick));
    m_connections->addWidget(makeSettingsRow(m_connectionsCard, title, hint, buttons));
}

void ProfileDialog::connectGitHub()
{
    SignInDialog dialog(m_session, this);
    if (!isActive()) {
        // Signed in for this profile only: the profile in use and git are left as they are.
        dialog.connectForOtherProfile([this](const core::HostAccount &user) {
            if (isNew()) {
                m_pending = user; // goes to the profile when it is made
                fetchPendingPicture(core::Host::gitHub(), user, QStringLiteral("github"));
            } else {
                Profile::instance().connectGitHub(m_id, user);
            }
            updateConnections();
        });
    }
    dialog.exec();
    updateConnections();
}

void ProfileDialog::connectServer()
{
    const QList<core::Host> held = gitLabsHeld();
    const std::optional<core::Host> chosen = ConnectServerDialog::ask(
        [held](const QString &id) {
            return std::any_of(held.cbegin(), held.cend(), [&id](const core::Host &host) { return host.id() == id; });
        },
        this, {}, kind() == core::ProfileKind::GitLab);
    if (chosen)
        connectHost(*chosen);
}

void ProfileDialog::connectHost(const core::Host &host)
{
    if (isActive()) {
        Connections &connections = Profile::instance().connections();
        HostSession &session = connections.addGitLab(host);
        SignInDialog(session, this).exec();
        if (!session.isSignedIn() && session.signedOutLogin().isEmpty())
            connections.removeGitLab(host.id()); // never signed in: nothing to keep
        updateConnections();
        return;
    }
    // Signed in for this profile only: the profile in use and git are left as they are.
    const std::unique_ptr<HostSession> session = Profile::instance().connections().detachedSession(host);
    SignInDialog dialog(*session, this);
    dialog.connectForOtherProfile([this, host](const core::HostAccount &user) {
        if (isNew()) {
            m_pendingGitLabs.append({host, user}); // goes to the profile when it is made
            fetchPendingPicture(host, user, sourceOf(host));
        } else {
            Profile::instance().connectGitLab(m_id, host, user);
        }
        updateConnections();
    });
    dialog.exec();
}

void ProfileDialog::removeConnection(const QString &source)
{
    Profile &profile = Profile::instance();
    if (source == QLatin1String("github")) {
        if (isNew())
            dropPending();
        else
            profile.removeGitHub(m_id);
        return;
    }
    const QString hostId = source.mid(QStringLiteral("gitlab/").size());
    if (isNew())
        dropPendingGitLab(hostId);
    else if (isActive())
        profile.connections().removeGitLab(hostId);
    else
        profile.removeGitLabFor(m_id, hostId);
}

void ProfileDialog::dropPending()
{
    if (m_pending.isValid() && !Profile::instance().loginUsedByOther(QString(), m_pending.login))
        m_session.forgetToken(m_pending.login);
    m_pending = {};
    m_pendingPictures.remove(QStringLiteral("github"));
}

void ProfileDialog::dropPendingGitLab(const QString &hostId)
{
    Profile &profile = Profile::instance();
    for (qsizetype index = m_pendingGitLabs.size() - 1; index >= 0; --index) {
        const PendingGitLab &gitLab = m_pendingGitLabs.at(index);
        if (!hostId.isEmpty() && gitLab.host.id() != hostId)
            continue;
        if (!profile.gitLabLoginUsedByOther(QString(), gitLab.host.id(), gitLab.user.login))
            profile.connections().detachedSession(gitLab.host)->forgetToken(gitLab.user.login);
        m_pendingPictures.remove(sourceOf(gitLab.host));
        m_pendingGitLabs.removeAt(index);
    }
}

void ProfileDialog::reject()
{
    if (isNew()) {
        dropPending(); // a profile that was never made keeps no account
        dropPendingGitLab(QString());
    }
    QDialog::reject();
}

// ---- Save ----

void ProfileDialog::showProblem(const QString &text)
{
    m_problem->setText(text);
    m_problem->show();
}

void ProfileDialog::applyPicture(const QString &single)
{
    Profile &profile = Profile::instance();
    if (!single.isEmpty()) {
        profile.setPictureSourceFor(m_id, single);
        return;
    }
    // A Workspace's own picture: chosen (or taken from its account) now, removed, or kept as it was.
    if (m_ownImageChanged && !m_ownGif.isEmpty()) {
        if (!profile.useGifFor(m_id, m_ownGif))
            showProblem(core::L(QStringLiteral("profile.notAPicture")));
    } else if (m_ownImageChanged && !m_ownImage.isNull()) {
        if (!profile.usePictureFor(m_id, m_ownImage))
            showProblem(core::L(QStringLiteral("profile.notAPicture")));
    } else if (m_ownImage.isNull() && (m_ownImageChanged || m_savedPictureSource != QLatin1String("none"))) {
        profile.setPictureSourceFor(m_id, QStringLiteral("none"));
    }
}

void ProfileDialog::accept()
{
    const core::ProfileKind chosen = kind();
    const QString label = m_label->text().trimmed();
    const QString single = singleSource();
    QString name = m_name->text().trimmed();
    QString email = m_email->text().trimmed();
    if (chosen == core::ProfileKind::Workspace) {
        if (name.isEmpty() || email.isEmpty()) {
            showProblem(core::L(QStringLiteral("profile.needNameAndEmail")));
            return;
        }
        if (!looksLikeEmail(email)) {
            showProblem(core::L(QStringLiteral("profile.emailLooksWrong")));
            return;
        }
    } else {
        const QString site = chosen == core::ProfileKind::GitHub ? QStringLiteral("GitHub") : QStringLiteral("GitLab");
        if (chosen == core::ProfileKind::GitLab && onlyGitLabs(gitLabsHeld()).size() > 1) {
            showProblem(core::L(QStringLiteral("profiles.keepOneGitLab")));
            return;
        }
        if (single.isEmpty()) {
            showProblem(core::L(QStringLiteral("profiles.needAccount"), {{QStringLiteral("host"), site}}));
            return;
        }
        // The account's name and email are kept as the typed ones too, for if it ever becomes a Workspace.
        std::tie(name, email) = sourceIdentity(single);
    }

    // Accounts the new kind doesn't have are taken off, after saying so.
    QStringList going;
    if (chosen == core::ProfileKind::GitLab && !gitHubLogin().isEmpty())
        going.append(QStringLiteral("github"));
    for (const core::Host &host : gitLabsHeld()) {
        if (chosen == core::ProfileKind::GitHub || (chosen == core::ProfileKind::GitLab && host.kind() != core::HostKind::GitLab))
            going.append(sourceOf(host));
    }
    if (!going.isEmpty()) {
        QStringList names;
        for (const QString &source : going)
            names.append(source == QLatin1String("github") ? QStringLiteral("GitHub") : source.mid(QStringLiteral("gitlab/").size()));
        if (QMessageBox::question(this, core::L(QStringLiteral("profiles.kindDropsQuestion")),
                                  core::L(QStringLiteral("profiles.kindDropsBody"), {{QStringLiteral("accounts"), names.join(QStringLiteral(", "))}}),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        for (const QString &source : going)
            removeConnection(source);
    }

    Profile &profile = Profile::instance();
    const QString identity = single.isEmpty() ? QStringLiteral("custom") : single;
    if (isNew()) {
        m_id = profile.createProfile(label, name, email);
        profile.setKind(m_id, chosen);
        if (m_pending.isValid())
            profile.connectGitHub(m_id, std::exchange(m_pending, {}));
        for (const PendingGitLab &gitLab : std::exchange(m_pendingGitLabs, {}))
            profile.connectGitLab(m_id, gitLab.host, gitLab.user);
        profile.setIdentitySource(m_id, identity);
    } else {
        profile.setKind(m_id, chosen);
        if (isActive() && single.isEmpty()) {
            profile.saveIdentity(label, name, email);
            profile.setIdentitySource(m_id, identity);
        } else {
            profile.saveProfile({m_id, label, name, email});
            profile.setIdentitySource(m_id, identity);
        }
    }
    applyPicture(single);
    QDialog::accept();
}

} // namespace gitease::ui
