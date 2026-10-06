#include "ui/dialogs/ProfileDialog.h"

#include "core/i18n/Localization.h"
#include "ui/dialogs/SignInDialog.h"
#include "ui/online/Connections.h"
#include "ui/online/HostSession.h"
#include "ui/dialogs/ConnectGitLabDialog.h"
#include "ui/components/Buttons.h"
#include "ui/components/Paint.h"
#include "ui/components/SettingsParts.h"
#include "ui/shell/Profile.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

#include <tuple>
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

} // namespace

ProfileDialog::ProfileDialog(HostSession &session, const QString &profileId, QWidget *parent)
    : QDialog(parent)
    , m_session(session)
    , m_id(profileId)
    , m_picture(new QLabel(this))
    , m_useGitHub(new PillButton(core::L(QStringLiteral("profile.useGitHub")), PillButton::Variant::Ghost, this))
    , m_useGitLab(new PillButton(core::L(QStringLiteral("profile.useGitLab")), PillButton::Variant::Ghost, this))
    , m_remove(new PillButton(core::L(QStringLiteral("profile.removePicture")), PillButton::Variant::Ghost, this))
    , m_label(new QLineEdit(this))
    , m_name(new QLineEdit(this))
    , m_email(new QLineEdit(this))
    , m_identityFrom(new QComboBox(this))
    , m_problem(new QLabel(this))
    , m_save(nullptr)
{
    const Profile &profile = Profile::instance();
    setWindowTitle(core::L(isNew() ? QStringLiteral("profiles.newTitle") : QStringLiteral("profile.windowTitle")));
    const app::ProfileRecord record = isNew() ? app::ProfileRecord{} : profile.typedRecord(m_id);
    m_preview = isNew() ? QPixmap() : profile.pictureOf(m_id);
    const int gutter = themeSpace(QStringLiteral("lg"));
    constexpr int kFieldWidth = 300;

    // ---- The picture, with the name and email under it, like the top of a Settings page ----
    auto *choose = new PillButton(core::L(QStringLiteral("profile.choosePictureMore")), PillButton::Variant::Secondary, this);
    choose->setIconName(QStringLiteral("file-image"));
    connect(choose, &QPushButton::clicked, this, &ProfileDialog::choosePicture);
    static_cast<PillButton *>(m_useGitHub)->setIconName(QStringLiteral("github"));
    static_cast<PillButton *>(m_remove)->setIconName(QStringLiteral("close"));
    m_useGitHub->setToolTip(core::L(QStringLiteral("profile.useGitHubHint")));
    connect(m_useGitHub, &QPushButton::clicked, this, [this] {
        m_choice = PictureChoice::Connection;
        m_choiceSource = QStringLiteral("github");
        updatePicture();
    });
    static_cast<PillButton *>(m_useGitLab)->setIconName(QStringLiteral("gitlab"));
    m_useGitLab->setToolTip(core::L(QStringLiteral("profile.useGitLabHint")));
    connect(m_useGitLab, &QPushButton::clicked, this, [this] {
        m_choice = PictureChoice::Connection;
        m_choiceSource = m_gitLabSource;
        updatePicture();
    });
    // GitLabs belong to the profile in use (docs/08): the first one signed in with a picture is offered.
    if (isActive()) {
        for (const HostSession *gitLab : Profile::instance().connections().gitLabs()) {
            if (!Profile::instance().connectionPicture(gitLab->settingsPrefix()).isNull()) {
                m_gitLabSource = gitLab->settingsPrefix();
                break;
            }
        }
    }
    m_useGitLab->setVisible(!m_gitLabSource.isEmpty());
    m_remove->setToolTip(core::L(QStringLiteral("profile.removePictureHint")));
    connect(m_remove, &QPushButton::clicked, this, [this] {
        m_choice = PictureChoice::None;
        updatePicture();
    });
    m_heading = new QLabel(this);
    QFont headingFont = themeFont(QStringLiteral("hero"));
    headingFont.setBold(true);
    m_heading->setFont(headingFont);
    m_subheading = mutedLabel(QString(), QStringLiteral("md"), this);
    auto *pictureButtons = new QHBoxLayout;
    pictureButtons->setSpacing(themeSpace(QStringLiteral("xs")));
    pictureButtons->addWidget(choose);
    pictureButtons->addWidget(m_useGitHub);
    pictureButtons->addWidget(m_useGitLab);
    pictureButtons->addWidget(m_remove);
    pictureButtons->addStretch(1);
    auto *who = new QVBoxLayout;
    who->setSpacing(themeSpace(QStringLiteral("xs")));
    who->addStretch(1);
    who->addWidget(m_heading);
    who->addWidget(m_subheading);
    who->addSpacing(themeSpace(QStringLiteral("xs")));
    who->addLayout(pictureButtons);
    who->addStretch(1);
    auto *header = new QHBoxLayout;
    header->setSpacing(themeSpace(QStringLiteral("lg")));
    header->addWidget(m_picture, 0, Qt::AlignVCenter);
    header->addLayout(who, 1);

    // ---- Profile: what it's called and who its snapshots are from ----
    m_label->setText(record.label);
    m_typedName = isActive() && record.name.isEmpty() ? profile.name() : record.name;
    m_typedEmail = isActive() && record.email.isEmpty() ? profile.email() : record.email;
    m_name->setText(m_typedName);
    m_email->setText(m_typedEmail);
    // While the typed name and email are shown, editing them changes what "As typed here" keeps.
    connect(m_name, &QLineEdit::textEdited, this, [this](const QString &text) { m_typedName = text; });
    connect(m_email, &QLineEdit::textEdited, this, [this](const QString &text) { m_typedEmail = text; });
    connect(m_identityFrom, &QComboBox::currentIndexChanged, this, &ProfileDialog::showIdentitySource);
    m_label->setPlaceholderText(core::L(QStringLiteral("profiles.labelPlaceholder")));
    m_name->setPlaceholderText(core::L(QStringLiteral("profile.namePlaceholder")));
    m_email->setPlaceholderText(core::L(QStringLiteral("profile.emailPlaceholder")));
    connect(m_label, &QLineEdit::textChanged, this, &ProfileDialog::updatePicture);
    connect(m_name, &QLineEdit::textChanged, this, &ProfileDialog::updatePicture);
    connect(m_email, &QLineEdit::textChanged, this, &ProfileDialog::updatePicture);
    for (QWidget *field : {static_cast<QWidget *>(m_label), static_cast<QWidget *>(m_identityFrom), static_cast<QWidget *>(m_name),
                           static_cast<QWidget *>(m_email)})
        field->setFixedWidth(kFieldWidth);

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
        return std::pair{card, rows};
    };
    sections->addLayout(header);
    sections->addWidget(mutedLabel(core::L(isNew() ? QStringLiteral("profiles.newIntro") : QStringLiteral("profile.intro")),
                                   QStringLiteral("sm"), page));

    auto [aboutCard, aboutRows] = addSection(core::L(QStringLiteral("profiles.aboutSection")));
    aboutRows->addWidget(makeSettingsRow(aboutCard, core::L(QStringLiteral("profiles.label")), core::L(QStringLiteral("profiles.labelHint")), m_label));
    aboutRows->addWidget(makeSettingsRow(aboutCard, core::L(QStringLiteral("profiles.identityFrom")),
                                         core::L(QStringLiteral("profiles.identityFromHint")), m_identityFrom));
    aboutRows->addWidget(makeSettingsRow(aboutCard, core::L(QStringLiteral("profile.name")), QString(), m_name));
    aboutRows->addWidget(makeSettingsRow(aboutCard, core::L(QStringLiteral("profile.email")), core::L(QStringLiteral("profile.emailHint")), m_email));

    // ---- Connections: the accounts this profile signs in to; a new profile connects its own ----
    auto [connectionsCard, connectionRows] = addSection(core::L(QStringLiteral("profiles.connections")));
    m_connectionsCard = connectionsCard;
    m_connections = connectionRows;
    sections->addWidget(mutedLabel(core::L(QStringLiteral("profiles.moreHostsLater")), QStringLiteral("sm"), page));
    connect(&m_session, &HostSession::changed, this, &ProfileDialog::updateConnections);
    connect(&Profile::instance(), &Profile::profilesChanged, this, &ProfileDialog::updateConnections);
    // A GitLab's name and email arrive once it has answered after signing in.
    connect(&Profile::instance(), &Profile::profilesChanged, this, [this] {
        if (m_identityFrom->count() > 0)
            fillIdentitySources();
    });

    // ---- Delete: a profile not in use, after asking ----
    if (!isNew()) {
        auto [dangerCard, dangerRows] = addSection(core::L(QStringLiteral("profiles.dangerSection")));
        dangerCard->setOutlineToken(QStringLiteral("color.action.danger"));
        auto *remove = new PillButton(core::L(QStringLiteral("profiles.deleteButton")), PillButton::Variant::Destructive, dangerCard);
        const QString hint = core::L(isActive() ? QStringLiteral("profiles.cantDeleteActive") : QStringLiteral("profiles.deleteHint"));
        dangerRows->addWidget(makeSettingsRow(dangerCard, core::L(QStringLiteral("profiles.deleteLabel")), hint, remove));
        remove->setEnabled(!isActive());
        connect(remove, &QPushButton::clicked, this, &ProfileDialog::confirmDelete);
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

    updateConnections();
    fillIdentitySources();
    if (isActive()) {
        connect(&Profile::instance(), &Profile::profilesChanged, this, &ProfileDialog::fillIdentitySources);
        // Signed in but the account's details never came: ask again, so its picture and name can be used.
        connect(&m_session, &HostSession::changed, this, [this] {
            fillIdentitySources();
            updatePicture();
        });
        m_session.ensureDetails();
    }
    updatePicture();
}

void ProfileDialog::confirmDelete()
{
    const QString shown = m_label->text().trimmed().isEmpty() ? m_typedName : m_label->text().trimmed();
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

void ProfileDialog::fillIdentitySources()
{
    const Profile &profile = Profile::instance();
    const QSignalBlocker quiet(m_identityFrom);
    const QString chosen = m_identityFrom->count() > 0 ? m_identityFrom->currentData().toString()
                           : isNew()                   ? QStringLiteral("custom")
                                                       : profile.identitySource(m_id);
    m_identityFrom->clear();
    m_identityFrom->addItem(core::L(QStringLiteral("profiles.identityTyped")), QStringLiteral("custom"));
    // Each connection that knows a name and email can give them.
    const QString login = isNew() ? m_pending.login : profile.gitHubLoginOf(m_id);
    if (!login.isEmpty() && !sourceIdentity(QStringLiteral("github")).first.isEmpty())
        m_identityFrom->addItem(themeIcon(QStringLiteral("github")),
                                core::L(QStringLiteral("profiles.identityGitHub"), {{QStringLiteral("account"), login}}), QStringLiteral("github"));
    if (!isActive() && !isNew()) {
        for (const auto &[address, clientId] : profile.gitLabServersOf(m_id)) {
            const core::Host host = core::Host::gitLab(QUrl(address), clientId);
            const QString source = QStringLiteral("gitlab/") + host.id();
            const QString account = profile.gitLabLoginOf(m_id, host.id());
            if (host.isValid() && !account.isEmpty() && !sourceIdentity(source).first.isEmpty())
                m_identityFrom->addItem(themeIcon(QStringLiteral("gitlab")),
                                        core::L(QStringLiteral("profiles.identityHost"), {{QStringLiteral("host"), host.displayName()}, {QStringLiteral("account"), account}}),
                                        source);
        }
    }
    if (isActive()) {
        for (const HostSession *gitLab : profile.connections().gitLabs()) {
            const QString source = gitLab->settingsPrefix();
            const QString account = gitLab->isSignedIn() ? gitLab->user().login : gitLab->signedOutLogin();
            if (account.isEmpty() || sourceIdentity(source).first.isEmpty())
                continue;
            m_identityFrom->addItem(themeIcon(QStringLiteral("gitlab")),
                                    core::L(QStringLiteral("profiles.identityHost"),
                                            {{QStringLiteral("host"), gitLab->host().displayName()}, {QStringLiteral("account"), account}}),
                                    source);
        }
    }
    m_identityFrom->setCurrentIndex(std::max(0, m_identityFrom->findData(chosen)));
    m_identityFrom->setToolTip(core::L(QStringLiteral("profiles.identityFromHint")));
    m_identityFrom->setEnabled(m_identityFrom->count() > 1);
    showIdentitySource();
}

void ProfileDialog::showIdentitySource()
{
    const QString source = m_identityFrom->currentData().toString();
    const bool typed = source.isEmpty() || source == QLatin1String("custom");
    if (typed) {
        m_name->setText(m_typedName);
        m_email->setText(m_typedEmail);
    } else {
        const auto [name, email] = sourceIdentity(source);
        m_name->setText(name);
        m_email->setText(email);
    }
    // A connection's name and email are its own: shown greyed, changed on that site.
    m_name->setEnabled(typed);
    m_email->setEnabled(typed);
}

bool ProfileDialog::isActive() const
{
    const Profile &profile = Profile::instance();
    return !isNew() && (!profile.hasProfiles() || m_id == profile.activeId());
}

void ProfileDialog::updateConnections()
{
    if (!m_connections)
        return;
    while (QLayoutItem *item = m_connections->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    Profile &profile = Profile::instance();
    // Where this profile's GitHub account stands: the session's for the profile in use, the one
    // just connected for a profile being made, the remembered one for any other.
    bool signedIn = false;
    QString login;
    if (isActive()) {
        signedIn = m_session.isSignedIn();
        login = signedIn ? m_session.user().login : m_session.signedOutLogin();
    } else if (isNew()) {
        signedIn = m_pending.isValid();
        login = m_pending.login;
    } else {
        signedIn = profile.isGitHubSignedIn(m_id);
        login = profile.gitHubLoginOf(m_id);
    }
    const QString what = signedIn            ? core::L(QStringLiteral("profiles.gitHubSignedIn"), {{QStringLiteral("account"), login}})
                         : !login.isEmpty() ? core::L(QStringLiteral("profiles.gitHubSignedOut"), {{QStringLiteral("account"), login}})
                                            : core::L(QStringLiteral("profiles.gitHubNone"));

    auto *buttons = new QWidget(m_connectionsCard);
    auto *line = new QHBoxLayout(buttons);
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(themeSpace(QStringLiteral("xs")));
    const auto addButton = [this, buttons, line](const QString &key, const QString &hintKey, const QString &iconName, PillButton::Variant variant,
                                                 auto onClick) {
        auto *button = new PillButton(core::L(key), variant, buttons);
        button->setIconName(iconName);
        button->setToolTip(core::L(hintKey));
        connect(button, &QPushButton::clicked, this, onClick);
        line->addWidget(button);
    };
    if (!signedIn) {
        addButton(login.isEmpty() ? QStringLiteral("profiles.connectGitHub") : QStringLiteral("profiles.signInAgain"),
                  QStringLiteral("profiles.connectHint"), QStringLiteral("github"), PillButton::Variant::Secondary, [this] {
                      SignInDialog dialog(m_session, this);
                      if (!isActive()) {
                          dialog.connectForOtherProfile([this](const core::HostAccount &user) {
                              if (isNew())
                                  m_pending = user; // goes to the profile when it is made
                              else
                                  Profile::instance().connectGitHub(m_id, user);
                              updateConnections();
                              fillIdentitySources();
                          });
                      }
                      dialog.exec();
                  });
    } else {
        addButton(QStringLiteral("account.signOut"), QStringLiteral("profiles.signOutHint"), QStringLiteral("sign-out"), PillButton::Variant::Ghost,
                  [this] {
                      if (QMessageBox::question(this, core::L(QStringLiteral("account.signOutQuestion")),
                                                core::L(QStringLiteral("account.giteaseWontAbleSyncProjectsUntil")),
                                                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                          return;
                      if (isNew())
                          dropPending();
                      else
                          Profile::instance().signOutGitHub(m_id);
                      updateConnections();
                      fillIdentitySources();
                  });
    }
    if (signedIn || !login.isEmpty()) {
        addButton(QStringLiteral("profiles.removeConnection"), QStringLiteral("profiles.removeConnectionHint"), QStringLiteral("close"),
                  PillButton::Variant::Ghost, [this] {
                      if (QMessageBox::question(this, core::L(QStringLiteral("profiles.removeConnectionQuestion")),
                                                core::L(QStringLiteral("profiles.removeConnectionBody")),
                                                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                          return;
                      if (isNew())
                          dropPending();
                      else
                          Profile::instance().removeGitHub(m_id);
                      updateConnections();
                      fillIdentitySources();
                  });
    }
    QWidget *row = makeSettingsRow(m_connectionsCard, QStringLiteral("GitHub"), what, buttons);
    buttons->setToolTip(QString());
    m_connections->addWidget(row);
    addGitLabRows();
}

void ProfileDialog::addGitLabRows()
{
    if (isNew()) {
        // A profile being made gets its GitLabs once it exists (Edit it from the picker).
        auto *hint = new QLabel(core::L(QStringLiteral("profiles.gitLabAfterMaking")), m_connectionsCard);
        hint->setWordWrap(true);
        hint->setForegroundRole(QPalette::PlaceholderText);
        m_connections->addWidget(makeSettingsRow(m_connectionsCard, QStringLiteral("GitLab"), QString(), hint));
        return;
    }
    if (!isActive()) {
        addOtherProfileGitLabRows();
        return;
    }
    Connections &connections = Profile::instance().connections();
    for (HostSession *session : connections.gitLabs()) {
        const QString login = session->isSignedIn() ? session->user().login : session->signedOutLogin();
        const QString what = session->isSignedIn() ? core::L(QStringLiteral("profiles.gitHubSignedIn"), {{QStringLiteral("account"), login}})
                             : !login.isEmpty()    ? core::L(QStringLiteral("profiles.gitHubSignedOut"), {{QStringLiteral("account"), login}})
                                                   : core::L(QStringLiteral("profiles.gitHubNone"));
        const QVariantMap host{{QStringLiteral("host"), session->host().displayName()}};
        auto *buttons = new QWidget(m_connectionsCard);
        auto *line = new QHBoxLayout(buttons);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(themeSpace(QStringLiteral("xs")));
        QPointer<HostSession> guarded(session);
        if (!session->isSignedIn()) {
            auto *signIn = new PillButton(core::L(QStringLiteral("profiles.signInAgain")), PillButton::Variant::Secondary, buttons);
            signIn->setIconName(QStringLiteral("gitlab"));
            signIn->setToolTip(core::L(QStringLiteral("profiles.signInToHostHint"), host));
            connect(signIn, &QPushButton::clicked, this, [this, guarded] {
                if (guarded)
                    SignInDialog(*guarded, this).exec();
                updateConnections();
            });
            line->addWidget(signIn);
        } else {
            auto *signOut = new PillButton(core::L(QStringLiteral("account.signOut")), PillButton::Variant::Ghost, buttons);
            signOut->setIconName(QStringLiteral("sign-out"));
            signOut->setToolTip(core::L(QStringLiteral("profiles.signOutHint")));
            connect(signOut, &QPushButton::clicked, this, [this, guarded] {
                if (QMessageBox::question(this, core::L(QStringLiteral("account.signOutQuestion")),
                                          core::L(QStringLiteral("account.giteaseWontAbleSyncProjectsUntil")),
                                          QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                    return;
                if (guarded)
                    guarded->signOut();
                updateConnections();
            });
            line->addWidget(signOut);
        }
        auto *remove = new PillButton(core::L(QStringLiteral("profiles.removeConnection")), PillButton::Variant::Ghost, buttons);
        remove->setIconName(QStringLiteral("close"));
        remove->setToolTip(core::L(QStringLiteral("profiles.removeConnectionHint")));
        const QString id = session->host().id();
        connect(remove, &QPushButton::clicked, this, [this, id, host] {
            if (QMessageBox::question(this, core::L(QStringLiteral("profiles.removeHostQuestion"), host),
                                      core::L(QStringLiteral("profiles.removeHostBody"), host), QMessageBox::Yes | QMessageBox::No,
                                      QMessageBox::No) != QMessageBox::Yes)
                return;
            Profile::instance().connections().removeGitLab(id);
            updateConnections();
        });
        line->addWidget(remove);
        m_connections->addWidget(makeSettingsRow(m_connectionsCard, session->host().displayName(), what, buttons));
    }

    auto *connect = new PillButton(core::L(QStringLiteral("profiles.connectGitLab")), PillButton::Variant::Secondary, m_connectionsCard);
    connect->setIconName(QStringLiteral("gitlab"));
    connect->setToolTip(core::L(QStringLiteral("profiles.connectGitLabHint")));
    QObject::connect(connect, &QPushButton::clicked, this, [this] {
        Connections &connections = Profile::instance().connections();
        const std::optional<core::Host> chosen = ConnectGitLabDialog::ask(
            [&connections](const QString &id) { return connections.forHost(id) != nullptr; }, this);
        if (!chosen)
            return;
        HostSession &session = connections.addGitLab(*chosen);
        SignInDialog(session, this).exec();
        if (!session.isSignedIn() && session.signedOutLogin().isEmpty())
            connections.removeGitLab(chosen->id()); // never signed in: nothing to keep
        updateConnections();
    });
    m_connections->addWidget(makeSettingsRow(m_connectionsCard, QStringLiteral("GitLab"), core::L(QStringLiteral("profiles.gitLabRowHint")), connect));
}

void ProfileDialog::addOtherProfileGitLabRows()
{
    Profile &profile = Profile::instance();
    for (const auto &[address, clientId] : profile.gitLabServersOf(m_id)) {
        const core::Host host = core::Host::gitLab(QUrl(address), clientId);
        if (!host.isValid())
            continue;
        const QString login = profile.gitLabLoginOf(m_id, host.id());
        const QString what = login.isEmpty() ? core::L(QStringLiteral("profiles.gitHubNone"))
                                             : core::L(QStringLiteral("profiles.gitHubSignedIn"), {{QStringLiteral("account"), login}});
        auto *remove = new PillButton(core::L(QStringLiteral("profiles.removeConnection")), PillButton::Variant::Ghost, m_connectionsCard);
        remove->setIconName(QStringLiteral("close"));
        remove->setToolTip(core::L(QStringLiteral("profiles.removeConnectionHint")));
        const QVariantMap named{{QStringLiteral("host"), host.displayName()}};
        connect(remove, &QPushButton::clicked, this, [this, id = host.id(), named] {
            if (QMessageBox::question(this, core::L(QStringLiteral("profiles.removeHostQuestion"), named),
                                      core::L(QStringLiteral("profiles.removeHostBody"), named), QMessageBox::Yes | QMessageBox::No,
                                      QMessageBox::No) != QMessageBox::Yes)
                return;
            Profile::instance().removeGitLabFor(m_id, id);
            updateConnections();
            fillIdentitySources();
        });
        m_connections->addWidget(makeSettingsRow(m_connectionsCard, host.displayName(), what, remove));
    }
    auto *connectButton = new PillButton(core::L(QStringLiteral("profiles.connectGitLab")), PillButton::Variant::Secondary, m_connectionsCard);
    connectButton->setIconName(QStringLiteral("gitlab"));
    connectButton->setToolTip(core::L(QStringLiteral("profiles.connectGitLabHint")));
    connect(connectButton, &QPushButton::clicked, this, [this] {
        Profile &profile = Profile::instance();
        const std::optional<core::Host> chosen = ConnectGitLabDialog::ask(
            [this, &profile](const QString &id) { return !profile.gitLabLoginOf(m_id, id).isEmpty(); }, this);
        if (!chosen)
            return;
        // Signed in for that profile only: the profile in use and git are left as they are.
        const std::unique_ptr<HostSession> session = profile.connections().detachedSession(*chosen);
        SignInDialog dialog(*session, this);
        dialog.connectForOtherProfile([this, host = *chosen](const core::HostAccount &user) {
            Profile::instance().connectGitLab(m_id, host, user);
            updateConnections();
            fillIdentitySources();
        });
        dialog.exec();
    });
    m_connections->addWidget(makeSettingsRow(m_connectionsCard, QStringLiteral("GitLab"), core::L(QStringLiteral("profiles.gitLabRowHint")), connectButton));
}

void ProfileDialog::dropPending()
{
    if (m_pending.isValid() && !Profile::instance().loginUsedByOther(QString(), m_pending.login))
        m_session.forgetToken(m_pending.login);
    m_pending = {};
}

void ProfileDialog::reject()
{
    if (isNew())
        dropPending(); // a profile that was never made keeps no account
    QDialog::reject();
}

std::pair<QString, QString> ProfileDialog::sourceIdentity(const QString &source) const
{
    if (isNew()) {
        if (source != QLatin1String("github") || !m_pending.isValid())
            return {};
        return {m_pending.name.isEmpty() ? m_pending.login : m_pending.name, m_pending.email.isEmpty() ? m_pending.noReplyEmail() : m_pending.email};
    }
    return Profile::instance().connectionIdentity(m_id, source);
}

void ProfileDialog::choosePicture()
{
    const QString path = QFileDialog::getOpenFileName(this, core::L(QStringLiteral("profile.chooseTitle")), QString(),
                                                      core::L(QStringLiteral("profile.pictureFilter"))
                                                          + QStringLiteral(" (*.png *.jpg *.jpeg *.webp *.bmp *.gif)"));
    if (path.isEmpty())
        return;
    const QPixmap picture = Profile::squared(path);
    if (picture.isNull()) {
        showProblem(core::L(QStringLiteral("profile.notAPicture")));
        return;
    }
    m_problem->hide();
    m_choice = PictureChoice::Image;
    m_imagePath = path;
    m_preview = picture;
    updatePicture();
}

void ProfileDialog::updatePicture()
{
    const Profile &profile = Profile::instance();
    const QPixmap gitHub = isNew() ? QPixmap() : profile.gitHubPictureOf(m_id);
    if (m_choice == PictureChoice::Connection)
        m_preview = m_choiceSource == QLatin1String("github") ? gitHub : profile.connectionPicture(m_choiceSource);
    else if (m_choice == PictureChoice::None)
        m_preview = {};

    const qreal ratio = devicePixelRatioF();
    const int side = 2 * Theme::instance().size(QStringLiteral("avatar.lg"), 32);
    QPixmap shown(QSize(side, side) * ratio);
    shown.setDevicePixelRatio(ratio);
    shown.fill(Qt::transparent);
    QPainter painter(&shown);
    paintAvatar(painter, QRectF(0, 0, side, side), m_name->text(), m_email->text(), m_preview);
    painter.end();
    m_picture->setPixmap(shown);
    const QString label = m_label->text().trimmed();
    const QString name = m_name->text().trimmed();
    m_heading->setText(!label.isEmpty() ? label : !name.isEmpty() ? name : core::L(QStringLiteral("profiles.newTitle")));
    m_subheading->setText(!label.isEmpty() && !name.isEmpty() ? name + QStringLiteral(" · ") + m_email->text().trimmed() : m_email->text().trimmed());
    m_picture->setFixedSize(side, side);
    m_picture->setAccessibleName(core::L(QStringLiteral("profile.windowTitle")));

    const auto showsNow = [this, &profile](const QString &source) {
        return (m_choice == PictureChoice::Connection && m_choiceSource == source)
               || (m_choice == PictureChoice::Keep && isActive() && profile.pictureSource() == source);
    };
    const bool noneNow = m_choice == PictureChoice::None || m_preview.isNull();
    m_useGitHub->setEnabled(!gitHub.isNull() && !showsNow(QStringLiteral("github")));
    m_useGitLab->setEnabled(!m_gitLabSource.isEmpty() && !showsNow(m_gitLabSource));
    m_remove->setEnabled(!noneNow);
}

void ProfileDialog::showProblem(const QString &text)
{
    m_problem->setText(text);
    m_problem->show();
}

void ProfileDialog::applyPicture()
{
    Profile &profile = Profile::instance();
    switch (m_choice) {
    case PictureChoice::Image:
        if (!profile.useImageFor(m_id, m_imagePath))
            showProblem(core::L(QStringLiteral("profile.notAPicture")));
        break;
    case PictureChoice::Connection:
        profile.setPictureSourceFor(m_id, m_choiceSource);
        break;
    case PictureChoice::None:
        profile.setPictureSourceFor(m_id, QStringLiteral("none"));
        break;
    case PictureChoice::Keep:
        break;
    }
}

void ProfileDialog::accept()
{
    const QString label = m_label->text().trimmed();
    const QString source = m_identityFrom->currentData().toString().isEmpty() ? QStringLiteral("custom") : m_identityFrom->currentData().toString();
    const bool typed = source == QLatin1String("custom");
    QString name = m_typedName.trimmed();
    QString email = m_typedEmail.trimmed();
    if (!typed && (name.isEmpty() || email.isEmpty())) {
        // Nothing typed yet: the connection's are kept as the typed ones too, for if it goes later.
        std::tie(name, email) = sourceIdentity(source);
    }
    if (typed && (name.isEmpty() || email.isEmpty())) {
        showProblem(core::L(QStringLiteral("profile.needNameAndEmail")));
        return;
    }
    if (typed && !looksLikeEmail(email)) {
        showProblem(core::L(QStringLiteral("profile.emailLooksWrong")));
        return;
    }
    Profile &profile = Profile::instance();
    if (isNew()) {
        m_id = profile.createProfile(label, name, email);
        if (m_pending.isValid())
            profile.connectGitHub(m_id, std::exchange(m_pending, {}));
        profile.setIdentitySource(m_id, source);
    } else if (isActive() && typed) {
        profile.saveIdentity(label, name, email);
    } else {
        profile.saveProfile({m_id, label, name, email});
        profile.setIdentitySource(m_id, source);
    }
    applyPicture();
    QDialog::accept();
}

} // namespace gitease::ui
