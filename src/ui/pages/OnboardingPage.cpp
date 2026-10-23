#include "ui/pages/OnboardingPage.h"

#include "core/i18n/Localization.h"
#include "core/model/Identity.h"
#include "core/service/IGitBackend.h"
#include "ui/OperationFeedback.h"
#include "ui/shell/Profile.h"
#include "ui/components/FlowLayout.h"
#include "ui/components/Buttons.h"
#include "ui/components/Labels.h"
#include "ui/components/PageScale.h"
#include "ui/dialogs/SignInDialog.h"
#include "ui/online/HostSession.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Mascot.h"
#include "ui/theme/Theme.h"

#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QResizeEvent>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <memory>

namespace gitease::ui {
namespace {

/// The size the page was drawn for; it grows from here with the window (PageScale).
constexpr QSize kDesignSize(1440, 900);
/// The share of the window kept free at the sides and the top, as on the Projects screen.
constexpr double kSideShare = 0.025;
constexpr double kTopShare = 0.035;
/// The width of a step's centred column at scale 1: running text, and the tour's row of cards.
constexpr int kTextWidth = 760;
constexpr int kTourWidth = 1080;

/// Marks `widget` to get font `token` grown with the page (OnboardingPage::applyScale).
void scaleFont(QWidget *widget, const QString &token, bool bold = false)
{
    widget->setProperty("gitease.fontToken", token);
    widget->setProperty("gitease.fontBold", bold);
    widget->setFont(scaledFont(token, 1.0, bold));
}

/// A label for running text on the page: wrapped, muted when `muted`.
QLabel *textLabel(const QString &text, const QString &fontToken, bool muted, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    scaleFont(label, fontToken);
    if (muted) {
        QPalette palette = label->palette();
        palette.setColor(QPalette::WindowText, themeColor(QStringLiteral("color.text.muted")));
        label->setPalette(palette);
    }
    return label;
}

/// One card of the tour: an icon, a name and what it is for.
QWidget *tourCard(const QString &iconName, const QString &title, const QString &body, QWidget *parent)
{
    auto *card = new Card(parent);
    auto *icon = new QLabel(card);
    const int size = themeSpace(QStringLiteral("xl")) * 2;
    icon->setPixmap(Icons::instance().pixmap(iconName, size, QStringLiteral("color.accent.text")));
    auto *name = new QLabel(title, card);
    scaleFont(name, QStringLiteral("title"), true);
    auto *layout = new QVBoxLayout(card);
    const int pad = themeSpace(QStringLiteral("lg"));
    layout->setContentsMargins(pad, pad, pad, pad);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addWidget(icon);
    layout->addWidget(name);
    layout->addWidget(textLabel(body, QStringLiteral("md"), true, card));
    layout->addStretch();
    return card;
}

} // namespace

OnboardingPage::OnboardingPage(HostSession &session, QWidget *parent)
    : QWidget(parent)
    , m_session(session)
    , m_steps(new QStackedWidget(this))
    , m_back(new PillButton(core::L(QStringLiteral("onboarding.back")), PillButton::Variant::Ghost, this))
    , m_next(new PillButton(core::L(QStringLiteral("onboarding.next")), PillButton::Variant::Primary, this))
    , m_skip(new PillButton(core::L(QStringLiteral("onboarding.skip")), PillButton::Variant::Ghost, this))
    , m_content(new QWidget(this))
{
    m_steps->addWidget(makeWelcome());
    m_steps->addWidget(makeTour());
    m_steps->addWidget(makeName());
    m_steps->addWidget(makeSignIn());
    m_steps->addWidget(makeStart());

    auto *dots = new QHBoxLayout;
    dots->setSpacing(themeSpace(QStringLiteral("sm")));
    dots->addStretch();
    for (int i = 0; i < StepCount; ++i) {
        auto *dot = new QLabel(m_content);
        dot->setFixedSize(themeSpace(QStringLiteral("sm")), themeSpace(QStringLiteral("sm")));
        m_dots.append(dot);
        dots->addWidget(dot);
    }
    dots->addStretch();

    m_skip->setToolTip(core::L(QStringLiteral("onboarding.skipHint")));
    connect(m_back, &QPushButton::clicked, this, [this] { goTo(m_steps->currentIndex() - 1); });
    connect(m_next, &QPushButton::clicked, this, [this] {
        if (m_steps->currentIndex() == Name)
            saveName();
        if (m_steps->currentIndex() == Start)
            leave();
        else
            goTo(m_steps->currentIndex() + 1);
    });
    connect(m_skip, &QPushButton::clicked, this, &OnboardingPage::leave);

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_skip);
    buttons->addStretch();
    buttons->addWidget(m_back);
    buttons->addWidget(m_next);

    auto *contentLayout = new QVBoxLayout(m_content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(themeSpace(QStringLiteral("xl")));
    contentLayout->addLayout(dots);
    contentLayout->addWidget(m_steps, 1);
    contentLayout->addLayout(buttons);

    for (PillButton *button : {m_back, m_next, m_skip})
        scaleFont(button, QStringLiteral("md"), button == m_next);

    connect(&m_session, &HostSession::changed, this, &OnboardingPage::updateSignIn);
    updateSignIn();
    goTo(Welcome);
}

QWidget *OnboardingPage::makeStep(const QString &title, const QString &body, QWidget *content, int columnWidth)
{
    auto *page = new QWidget(m_steps);
    auto *column = new QWidget(page);
    column->setProperty("gitease.columnWidth", columnWidth);
    column->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto *heading = new QLabel(title, column);
    scaleFont(heading, QStringLiteral("hero"), true);
    heading->setWordWrap(true);
    auto *layout = new QVBoxLayout(column);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("lg")));
    layout->addStretch(1);
    layout->addWidget(heading);
    layout->addWidget(textLabel(body, QStringLiteral("title"), true, column));
    if (content) {
        content->setParent(column);
        layout->addSpacing(themeSpace(QStringLiteral("md")));
        layout->addWidget(content);
    }
    layout->addStretch(2);
    auto *centre = new QHBoxLayout(page);
    centre->setContentsMargins(0, 0, 0, 0);
    centre->addStretch(1);
    centre->addWidget(column, 8);
    centre->addStretch(1);
    return page;
}

QWidget *OnboardingPage::makeWelcome()
{
    auto *promises = new QWidget;
    auto *list = new QVBoxLayout(promises);
    list->setContentsMargins(0, 0, 0, 0);
    list->setSpacing(themeSpace(QStringLiteral("md")));
    for (const auto &[icon, key] : {std::pair{"put-aside", "onboarding.promiseNothingLost"},
                                    std::pair{"save", "onboarding.promiseSnapshots"},
                                    std::pair{"sync", "onboarding.promiseTogether"}}) {
        auto *row = new QHBoxLayout;
        row->setSpacing(themeSpace(QStringLiteral("md")));
        auto *glyph = new QLabel(promises);
        glyph->setPixmap(Icons::instance().pixmap(QString::fromLatin1(icon), themeSpace(QStringLiteral("xl")),
                                                  QStringLiteral("color.accent.text")));
        row->addWidget(glyph, 0, Qt::AlignTop);
        row->addWidget(textLabel(core::L(QString::fromLatin1(key)), QStringLiteral("md"), false, promises), 1);
        list->addLayout(row);
    }
    // The tutorial's first capybara (docs/capybara_expressions.md, "welcome") above the promises.
    auto *mascot = new QLabel(promises);
    mascot->setPixmap(tutorialMascot(QStringLiteral("welcome"), QStringLiteral("happy"), QStringLiteral("lg")));
    list->insertWidget(0, mascot, 0, Qt::AlignLeft);
    return makeStep(core::L(QStringLiteral("onboarding.welcomeTitle")), core::L(QStringLiteral("onboarding.welcomeBody")), promises, kTextWidth);
}

QWidget *OnboardingPage::makeName()
{
    auto *form = new QWidget;
    m_name = new QLineEdit(form);
    m_email = new QLineEdit(form);
    m_name->setPlaceholderText(core::L(QStringLiteral("onboarding.namePlaceholder")));
    m_email->setPlaceholderText(core::L(QStringLiteral("onboarding.emailPlaceholder")));
    m_nameProblem = textLabel(QString(), QStringLiteral("sm"), true, form);
    for (QLineEdit *field : {m_name, m_email})
        scaleFont(field, QStringLiteral("md"));
    auto *layout = new QFormLayout(form);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *nameLabel = new QLabel(core::L(QStringLiteral("onboarding.name")), form);
    auto *emailLabel = new QLabel(core::L(QStringLiteral("onboarding.email")), form);
    for (QLabel *label : {nameLabel, emailLabel})
        scaleFont(label, QStringLiteral("md"));
    layout->addRow(nameLabel, m_name);
    layout->addRow(emailLabel, m_email);
    layout->addRow(QString(), m_nameProblem);
    for (QLineEdit *field : {m_name, m_email})
        connect(field, &QLineEdit::textChanged, this, &OnboardingPage::updateButtons);
    return makeStep(core::L(QStringLiteral("onboarding.nameTitle")), core::L(QStringLiteral("onboarding.nameBody")), form, kTextWidth);
}

QWidget *OnboardingPage::makeSignIn()
{
    auto *box = new QWidget;
    m_signIn = new PillButton(core::L(QStringLiteral("onboarding.signIn")), PillButton::Variant::Secondary, box);
    m_signIn->setIconName(QStringLiteral("github"));
    scaleFont(m_signIn, QStringLiteral("md"));
    m_signInState = textLabel(QString(), QStringLiteral("md"), true, box);
    connect(m_signIn, &QPushButton::clicked, this, [this] {
        SignInDialog dialog(m_session, window());
        dialog.exec();
    });
    auto *layout = new QVBoxLayout(box);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addWidget(m_signIn, 0, Qt::AlignLeft);
    layout->addWidget(m_signInState);
    return makeStep(core::L(QStringLiteral("onboarding.signInTitle")), core::L(QStringLiteral("onboarding.signInBody")), box, kTextWidth);
}

QWidget *OnboardingPage::makeTour()
{
    auto *grid = new QWidget;
    auto *layout = new QGridLayout(grid);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
    const QList<std::pair<QString, std::pair<QString, QString>>> cards{
        {QStringLiteral("changed-files"), {core::L(QStringLiteral("onboarding.tourChanged")), core::L(QStringLiteral("onboarding.tourChangedBody"))}},
        {QStringLiteral("history"), {core::L(QStringLiteral("onboarding.tourHistory")), core::L(QStringLiteral("onboarding.tourHistoryBody"))}},
        {QStringLiteral("put-aside"), {core::L(QStringLiteral("onboarding.tourPutAside")), core::L(QStringLiteral("onboarding.tourPutAsideBody"))}},
        {QStringLiteral("sync"), {core::L(QStringLiteral("onboarding.tourSync")), core::L(QStringLiteral("onboarding.tourSyncBody"))}},
    };
    for (int i = 0; i < cards.size(); ++i) {
        layout->addWidget(tourCard(cards[i].first, cards[i].second.first, cards[i].second.second, grid), 0, i);
        layout->setColumnStretch(i, 1);
    }
    return makeStep(core::L(QStringLiteral("onboarding.tourTitle")), core::L(QStringLiteral("onboarding.tourBody")), grid, kTourWidth);
}

QWidget *OnboardingPage::makeStart()
{
    auto *box = new QWidget;
    auto *open = new PillButton(core::L(QStringLiteral("onboarding.openFolder")), PillButton::Variant::Primary, box);
    open->setIconName(QStringLiteral("open-folder"));
    auto *download = new PillButton(core::L(QStringLiteral("onboarding.download")), PillButton::Variant::Secondary, box);
    download->setIconName(QStringLiteral("get"));
    auto *practice = new PillButton(core::L(QStringLiteral("onboarding.practice")), PillButton::Variant::Secondary, box);
    m_practice = practice;
    m_open = open;
    practice->setIconName(QStringLiteral("help"));
    practice->setToolTip(core::L(QStringLiteral("onboarding.practiceHint")));
    scaleFont(open, QStringLiteral("md"), true);
    scaleFont(download, QStringLiteral("md"));
    scaleFont(practice, QStringLiteral("md"));
    connect(open, &QPushButton::clicked, this, [this] {
        emit finished();
        emit openFolderRequested();
    });
    connect(download, &QPushButton::clicked, this, [this] {
        emit finished();
        emit downloadRequested();
    });
    connect(practice, &QPushButton::clicked, this, [this] {
        emit finished();
        emit practiceRequested();
    });
    // Three buttons wrap onto a second line in a narrow window rather than lose their words.
    auto *layout = new FlowLayout(box, themeSpace(QStringLiteral("md")));
    layout->addWidget(open);
    layout->addWidget(download);
    layout->addWidget(practice);
    QWidget *page = makeStep(core::L(QStringLiteral("onboarding.startTitle")), core::L(QStringLiteral("onboarding.startBody")), box, kTextWidth);
    for (QLabel *label : page->findChildren<QLabel *>()) {
        if (label->text() == core::L(QStringLiteral("onboarding.startBody")))
            m_startBody = label;
    }
    return page;
}

void OnboardingPage::restart()
{
    goTo(Welcome);
}

void OnboardingPage::setTutorialOffered(bool offered)
{
    m_tutorialOffered = offered;
    // Finish is the way into the tutorial then: the same button twice would only puzzle, and opening
    // a project of your own is the other way, not the main one.
    m_practice->setVisible(!offered);
    m_open->setVariant(offered ? PillButton::Variant::Secondary : PillButton::Variant::Primary);
    if (m_startBody)
        m_startBody->setText(core::L(offered ? QStringLiteral("onboarding.startBodyTutorial") : QStringLiteral("onboarding.startBody")));
    updateButtons();
}

void OnboardingPage::leave()
{
    emit finished();
    if (m_tutorialOffered)
        emit practiceRequested();
}

void OnboardingPage::goTo(int step)
{
    step = std::clamp(step, 0, StepCount - 1);
    m_steps->setCurrentIndex(step);
    if (step == Name && m_backend) {
        auto identity = std::make_shared<core::Identity>();
        onFinished(this, m_backend->readIdentity([identity](const core::Identity &read) { *identity = read; }), [this, identity] {
            m_savedName = identity->name;
            m_savedEmail = identity->email;
            if (m_name->text().isEmpty())
                m_name->setText(identity->name);
            if (m_email->text().isEmpty())
                m_email->setText(identity->email);
            updateButtons();
        }, [](const core::UserFacingError &) {});
        m_name->setFocus();
    }
    for (int i = 0; i < m_dots.size(); ++i) {
        const QColor colour = themeColor(i == step ? QStringLiteral("color.accent.text") : QStringLiteral("color.line.subtle"));
        m_dots[i]->setStyleSheet(QStringLiteral("background: %1; border-radius: %2px;").arg(colour.name()).arg(m_dots[i]->width() / 2));
    }
    updateButtons();
}

void OnboardingPage::saveName()
{
    const QString name = m_name->text().trimmed();
    const QString email = m_email->text().trimmed();
    if (!m_backend || name.isEmpty() || !email.contains(QLatin1Char('@')))
        return;
    if (name == m_savedName && email == m_savedEmail)
        return;
    core::Identity identity;
    identity.name = name;
    identity.email = email;
    m_savedName = name;
    m_savedEmail = email;
    Profile::instance().saveIdentity(Profile::instance().active().label, identity.name, identity.email);
}

void OnboardingPage::updateButtons()
{
    const int step = m_steps->currentIndex();
    m_back->setVisible(step > Welcome);
    m_skip->setVisible(step < Start);
    m_skip->setToolTip(core::L(m_tutorialOffered ? QStringLiteral("onboarding.skipToTutorialHint") : QStringLiteral("onboarding.skipHint")));
    // Signing in is a choice: the way on says plainly that it goes on without it.
    const bool signedIn = m_session.isSignedIn();
    m_next->setText(core::L(step == Welcome  ? QStringLiteral("onboarding.begin")
                            : step == Start  ? (m_tutorialOffered ? QStringLiteral("onboarding.startTutorial") : QStringLiteral("onboarding.finish"))
                            : step == SignIn ? (signedIn ? QStringLiteral("onboarding.continue") : QStringLiteral("onboarding.continueWithout"))
                                             : QStringLiteral("onboarding.next")));
    bool ready = true;
    if (step == Name) {
        const QString email = m_email->text().trimmed();
        const bool emailOk = email.isEmpty() || email.contains(QLatin1Char('@'));
        const bool both = !m_name->text().trimmed().isEmpty() && email.contains(QLatin1Char('@'));
        m_nameProblem->setText(emailOk ? (both ? QString() : core::L(QStringLiteral("onboarding.nameLater")))
                                       : core::L(QStringLiteral("onboarding.emailProblem")));
        ready = emailOk;
    }
    m_next->setEnabled(ready);
}

void OnboardingPage::updateSignIn()
{
    if (!m_signIn)
        return;
    const bool signedIn = m_session.isSignedIn();
    m_signIn->setVisible(!signedIn);
    m_signInState->setText(signedIn ? core::L(QStringLiteral("onboarding.signedInAs"), {{QStringLiteral("login"), m_session.user().login}})
                                    : core::L(QStringLiteral("onboarding.signInLater")));
    updateButtons();
}

void OnboardingPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const int pad = themeSpace(QStringLiteral("xl"));
    const QMargins room(std::max(pad, int(width() * kSideShare)), std::max(pad, int(height() * kTopShare)),
                        std::max(pad, int(width() * kSideShare)), pad);
    const QRect area = rect().marginsRemoved(room);
    applyScale(pageScale(area.size(), kDesignSize));
    m_content->setGeometry(area);
}

void OnboardingPage::applyScale(double scale)
{
    if (std::abs(scale - m_scale) < 0.01 && m_scaledOnce)
        return;
    m_scale = scale;
    m_scaledOnce = true;
    for (QWidget *widget : findChildren<QWidget *>()) {
        const QVariant token = widget->property("gitease.fontToken");
        if (token.isValid())
            widget->setFont(scaledFont(token.toString(), scale, widget->property("gitease.fontBold").toBool()));
        const QVariant column = widget->property("gitease.columnWidth");
        if (column.isValid())
            widget->setMaximumWidth(scaled(column.toInt(), scale));
    }
    for (PillButton *button : {m_back, m_next, m_skip})
        button->setMinimumHeight(scaled(Theme::instance().size(QStringLiteral("control"), 28) + 4, scale));
}

} // namespace gitease::ui
