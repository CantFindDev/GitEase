#include "ui/pages/GitMissingPage.h"
#include "core/i18n/Localization.h"
#include "ui/components/PageScale.h"
#include "ui/theme/Theme.h"

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QResizeEvent>
#include <QVBoxLayout>

#include <algorithm>

namespace gitease::ui {
namespace {

/// The window size the page was drawn for; a bigger one grows it by pageScale.
constexpr QSize kDesignSize(1240, 775);
/// How wide the words and buttons run at the design size.
constexpr int kColumnWidth = 560;

} // namespace

GitMissingPage::GitMissingPage(QWidget *parent)
    : QWidget(parent)
    , m_title(new QLabel(this))
    , m_body(new QLabel(this))
    , m_downloadButton(new QPushButton(core::L(QStringLiteral("gitMissing.downloadGit")), this))
    , m_checkAgainButton(new QPushButton(core::L(QStringLiteral("gitMissing.checkAgain")), this))
{
    QFont titleFont = themeFont(QStringLiteral("hero"));
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    m_title->setWordWrap(true);

    m_body->setWordWrap(true);
    m_body->setTextFormat(Qt::RichText);
    m_body->setTextInteractionFlags(Qt::TextSelectableByMouse); // e.g. copy the install command

    connect(m_downloadButton, &QPushButton::clicked, this,
            [this] { QDesktopServices::openUrl(m_downloadUrl); });
    connect(m_checkAgainButton, &QPushButton::clicked, this, &GitMissingPage::checkAgainRequested);

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_downloadButton);
    buttons->addWidget(m_checkAgainButton);
    buttons->addStretch();

    m_column = new QWidget(this);
    auto *column = new QVBoxLayout(m_column);
    column->setContentsMargins(0, 0, 0, 0);
    column->addStretch(1);
    column->addWidget(m_title);
    column->addWidget(m_body);
    m_gap = new QSpacerItem(0, themeSpace(QStringLiteral("md")), QSizePolicy::Minimum, QSizePolicy::Fixed);
    column->addSpacerItem(m_gap);
    column->addLayout(buttons);
    column->addStretch(2);

    auto *outer = new QHBoxLayout(this);
    outer->addStretch(1);
    outer->addWidget(m_column, 0);
    outer->addStretch(1);

    applyScale(1.0);
    showSearching();
}

void GitMissingPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    applyScale(pageScale(event->size(), kDesignSize));
}

void GitMissingPage::applyScale(double scale)
{
    m_title->setFont(scaledFont(QStringLiteral("hero"), scale, true));
    m_body->setFont(scaledFont(QStringLiteral("md"), scale));
    for (QPushButton *button : {m_downloadButton, m_checkAgainButton})
    {
        button->setFont(scaledFont(QStringLiteral("md"), scale));
        button->setMinimumHeight(scaled(Theme::instance().size(QStringLiteral("control"), 28), scale));
    }
    m_column->setFixedWidth(std::min(scaled(kColumnWidth, scale), std::max(0, width() - 2 * themeSpace(QStringLiteral("xl")))));
    m_gap->changeSize(0, scaled(themeSpace(QStringLiteral("md")), scale), QSizePolicy::Minimum, QSizePolicy::Fixed);
    layout()->invalidate();
}

void GitMissingPage::showSearching()
{
    m_title->setText(core::L(QStringLiteral("gitMissing.gettingReadyMore")));
    m_body->setText(core::L(QStringLiteral("gitMissing.giteaseLookingGitComputer")));
    m_downloadButton->hide();
    m_checkAgainButton->hide();
}

void GitMissingPage::showMissing(const platform::GitInstallHelp &help)
{
    showHelp(core::L(QStringLiteral("gitMissing.%1.title").arg(help.id)),
             core::L(QStringLiteral("gitMissing.giteaseUsesFreeToolCalledGit")), help);
}

void GitMissingPage::showTooOld(const platform::GitInstallHelp &help, const QString &foundVersion,
                                const QString &requiredVersion)
{
    showHelp(core::L(QStringLiteral("gitMissing.gitNeedsUpdate")),
             core::L(QStringLiteral("gitMissing.computerHasGitVersionButGitease"), {{QStringLiteral("version"), foundVersion}, {QStringLiteral("version2"), requiredVersion}}),
             help);
}

void GitMissingPage::showHelp(const QString &title, const QString &intro, const platform::GitInstallHelp &help)
{
    m_title->setText(title);
    QString html = QStringLiteral("<p>%1</p><ol>").arg(intro.toHtmlEscaped());
    // The steps are one block of wording, a line each, so a translator sees them together.
    const QStringList steps = core::L(QStringLiteral("gitMissing.%1.steps").arg(help.id))
                                  .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &step : steps)
        html += QStringLiteral("<li>%1</li>").arg(step.toHtmlEscaped());
    html += QStringLiteral("</ol>");
    m_body->setText(html);

    m_downloadUrl = help.downloadUrl;
    m_downloadButton->setVisible(help.downloadUrl.isValid());
    m_checkAgainButton->show();
}

} // namespace gitease::ui
