#include "ui/dialogs/ProfileDialog.h"

#include "core/i18n/Localization.h"
#include "core/model/Identity.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "ui/OperationFeedback.h"
#include "ui/components/Buttons.h"
#include "ui/components/Paint.h"
#include "ui/shell/PresenceTracker.h"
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
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// The statuses a person can choose; Away comes by itself.
constexpr core::PresenceStatus kChoosable[] = {core::PresenceStatus::Online, core::PresenceStatus::DoNotDisturb,
                                               core::PresenceStatus::Invisible};

/// A round dot in `status`'s colour, for the status list.
QIcon statusDot(core::PresenceStatus status)
{
    const int size = themeSpace(QStringLiteral("md"));
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(themeColor(QStringLiteral("color.presence.") + core::Presence::statusKey(status)));
    painter.drawEllipse(QRectF(size * 0.2, size * 0.2, size * 0.6, size * 0.6));
    return QIcon(pixmap);
}

/// A muted, wrapping line of help under a field.
QLabel *hintLabel(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setFont(themeFont(QStringLiteral("sm")));
    label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

/// Whether `email` has the shape of an address: something, an @, and a dotted name after it.
bool looksLikeEmail(const QString &email)
{
    const qsizetype at = email.indexOf(QLatin1Char('@'));
    return at > 0 && email.indexOf(QLatin1Char('.'), at) > at + 1 && !email.endsWith(QLatin1Char('.'))
           && !email.contains(QLatin1Char(' '));
}

} // namespace

ProfileDialog::ProfileDialog(core::IGitBackend *backend, QWidget *parent)
    : QDialog(parent)
    , m_backend(backend)
    , m_picture(new QLabel(this))
    , m_useGitHub(new PillButton(core::L(QStringLiteral("profile.useGitHub")), PillButton::Variant::Ghost, this))
    , m_remove(new PillButton(core::L(QStringLiteral("profile.removePicture")), PillButton::Variant::Ghost, this))
    , m_name(new QLineEdit(this))
    , m_email(new QLineEdit(this))
    , m_status(new QComboBox(this))
    , m_statusHint(hintLabel(QString(), this))
    , m_problem(new QLabel(this))
    , m_save(nullptr)
{
    setWindowTitle(core::L(QStringLiteral("profile.windowTitle")));
    const Profile &profile = Profile::instance();
    m_preview = profile.picture();
    m_savedName = profile.name();
    m_savedEmail = profile.email();

    auto *choose = new PillButton(core::L(QStringLiteral("profile.choosePictureMore")), PillButton::Variant::Secondary, this);
    choose->setIconName(QStringLiteral("file-image"));
    connect(choose, &QPushButton::clicked, this, &ProfileDialog::choosePicture);
    static_cast<PillButton *>(m_useGitHub)->setIconName(QStringLiteral("github"));
    static_cast<PillButton *>(m_remove)->setIconName(QStringLiteral("close"));
    m_useGitHub->setToolTip(core::L(QStringLiteral("profile.useGitHubHint")));
    connect(m_useGitHub, &QPushButton::clicked, this, [this] {
        m_choice = PictureChoice::GitHub;
        updatePicture();
    });
    m_remove->setToolTip(core::L(QStringLiteral("profile.removePictureHint")));
    connect(m_remove, &QPushButton::clicked, this, [this] {
        m_choice = PictureChoice::None;
        updatePicture();
    });

    auto *pictureButtons = new QVBoxLayout;
    pictureButtons->setSpacing(themeSpace(QStringLiteral("xs")));
    pictureButtons->addWidget(choose, 0, Qt::AlignLeft);
    pictureButtons->addWidget(m_useGitHub, 0, Qt::AlignLeft);
    pictureButtons->addWidget(m_remove, 0, Qt::AlignLeft);
    pictureButtons->addWidget(hintLabel(core::L(QStringLiteral("profile.pictureShared")), this));
    auto *pictureRow = new QHBoxLayout;
    pictureRow->setSpacing(themeSpace(QStringLiteral("lg")));
    pictureRow->addWidget(m_picture, 0, Qt::AlignTop);
    pictureRow->addLayout(pictureButtons, 1);

    m_name->setText(m_savedName);
    m_email->setText(m_savedEmail);
    m_name->setPlaceholderText(core::L(QStringLiteral("profile.namePlaceholder")));
    m_email->setPlaceholderText(core::L(QStringLiteral("profile.emailPlaceholder")));
    m_name->setEnabled(m_backend != nullptr);
    m_email->setEnabled(m_backend != nullptr);
    connect(m_name, &QLineEdit::textChanged, this, &ProfileDialog::updatePicture);
    connect(m_email, &QLineEdit::textChanged, this, &ProfileDialog::updatePicture);
    if (m_backend) {
        auto identity = std::make_shared<core::Identity>();
        onFinished(this, m_backend->readIdentity([identity](const core::Identity &read) { *identity = read; }),
                   [this, identity] {
                       m_savedName = identity->name;
                       m_savedEmail = identity->email;
                       if (!m_name->isModified())
                           m_name->setText(identity->name);
                       if (!m_email->isModified())
                           m_email->setText(identity->email);
                   },
                   [](const core::UserFacingError &) {});
    }

    for (core::PresenceStatus status : kChoosable)
        m_status->addItem(statusDot(status), core::L(QStringLiteral("presence.") + core::Presence::statusKey(status)), int(status));
    m_status->setCurrentIndex(std::max(0, m_status->findData(int(PresenceTracker::instance().chosen()))));
    connect(m_status, &QComboBox::currentIndexChanged, this, &ProfileDialog::updateStatusHint);

    auto *form = new QFormLayout;
    form->setSpacing(themeSpace(QStringLiteral("sm")));
    form->addRow(core::L(QStringLiteral("profile.name")), m_name);
    form->addRow(core::L(QStringLiteral("profile.email")), m_email);
    form->addRow(QString(), hintLabel(core::L(m_backend ? QStringLiteral("profile.emailHint") : QStringLiteral("profile.noProject")), this));
    form->addRow(core::L(QStringLiteral("profile.status")), m_status);
    form->addRow(QString(), m_statusHint);

    QPalette problemPalette = m_problem->palette();
    problemPalette.setColor(QPalette::WindowText, themeColor(QStringLiteral("color.state.conflict")));
    m_problem->setPalette(problemPalette);
    m_problem->setWordWrap(true);
    m_problem->hide();

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    m_save = buttons->button(QDialogButtonBox::Save);
    m_save->setText(core::L(QStringLiteral("profile.save")));
    connect(buttons, &QDialogButtonBox::accepted, this, &ProfileDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
    layout->addWidget(hintLabel(core::L(QStringLiteral("profile.intro")), this));
    layout->addLayout(pictureRow);
    layout->addLayout(form);
    layout->addWidget(m_problem);
    layout->addStretch(1);
    layout->addWidget(buttons);
    setMinimumWidth(460);

    updatePicture();
    updateStatusHint();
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
    if (m_choice == PictureChoice::GitHub)
        m_preview = profile.gitHubPicture();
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
    m_picture->setFixedSize(side, side);
    m_picture->setAccessibleName(core::L(QStringLiteral("profile.windowTitle")));

    const QString source = profile.pictureSource();
    const bool githubNow = m_choice == PictureChoice::GitHub || (m_choice == PictureChoice::Keep && source == QLatin1String("github"));
    const bool noneNow = m_choice == PictureChoice::None || m_preview.isNull();
    m_useGitHub->setEnabled(profile.hasGitHubPicture() && !githubNow);
    m_remove->setEnabled(!noneNow);
}

void ProfileDialog::updateStatusHint()
{
    const auto status = core::PresenceStatus(m_status->currentData().toInt());
    m_statusHint->setText(core::L(QStringLiteral("presence.") + core::Presence::statusKey(status) + QStringLiteral("Hint")));
}

void ProfileDialog::showProblem(const QString &text)
{
    m_problem->setText(text);
    m_problem->show();
}

void ProfileDialog::applyPictureAndStatus()
{
    Profile &profile = Profile::instance();
    switch (m_choice) {
    case PictureChoice::Image:
        if (!profile.useImage(m_imagePath))
            showProblem(core::L(QStringLiteral("profile.notAPicture")));
        break;
    case PictureChoice::GitHub:
        profile.useGitHubPicture();
        break;
    case PictureChoice::None:
        profile.removePicture();
        break;
    case PictureChoice::Keep:
        break;
    }
    const auto status = core::PresenceStatus(m_status->currentData().toInt());
    if (status != PresenceTracker::instance().chosen())
        PresenceTracker::instance().choose(status);
}

void ProfileDialog::accept()
{
    const core::Identity identity{m_name->text().trimmed(), m_email->text().trimmed()};
    const bool identityChanged = m_backend && (identity.name != m_savedName || identity.email != m_savedEmail);
    if (identityChanged && !identity.isComplete()) {
        showProblem(core::L(QStringLiteral("profile.needNameAndEmail")));
        return;
    }
    if (identityChanged && !looksLikeEmail(identity.email)) {
        showProblem(core::L(QStringLiteral("profile.emailLooksWrong")));
        return;
    }
    applyPictureAndStatus();
    if (!identityChanged) {
        QDialog::accept();
        return;
    }
    m_save->setEnabled(false);
    onFinished(this, m_backend->saveIdentity(identity, /*forAllProjects=*/true),
               [this, identity] {
                   Profile::instance().setIdentity(identity.name, identity.email);
                   QDialog::accept();
               },
               [this](const core::UserFacingError &error) {
                   m_save->setEnabled(true);
                   showProblem(error.title());
               });
}

} // namespace gitease::ui
