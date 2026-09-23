#include "ui/views/HelpView.h"
#include "core/i18n/Localization.h"

#include "ui/views/ErrorLibraryView.h"
#include "ui/views/GitConsoleView.h"
#include "ui/theme/Theme.h"

#include <QHBoxLayout>
#include <QListWidget>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

QString guideText()
{
    return core::L(QStringLiteral("help.guide"));
}

} // namespace

HelpView::HelpView(core::IGitBackend &backend, QWidget *parent)
    : QWidget(parent)
    , m_sections(new QListWidget(this))
    , m_pages(new QStackedWidget(this))
    , m_errors(new ErrorLibraryView(this))
{
    auto *guide = new QTextBrowser(this);
    guide->setOpenExternalLinks(true);
    guide->setHtml(guideText());

    m_sections->addItem(core::L(QStringLiteral("help.howGiteaseWorks")));
    m_sections->addItem(core::L(QStringLiteral("help.whatDoesErrorMeanQuestion")));
    m_sections->addItem(core::L(QStringLiteral("help.runGitCommandAdvanced")));
    m_sections->setMaximumWidth(260);
    m_sections->setCurrentRow(0);
    m_sections->item(0)->setToolTip(core::L(QStringLiteral("help.shortGuidePlainWords")));
    m_sections->item(1)->setToolTip(core::L(QStringLiteral("help.lookUpAnyMessageGiteaseShowed")));
    m_sections->item(2)->setToolTip(core::L(QStringLiteral("help.peopleWhoKnowGitRunCommands")));

    m_pages->addWidget(guide);
    m_pages->addWidget(m_errors);
    m_pages->addWidget(new GitConsoleView(backend, this));
    connect(m_sections, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, themeSpace(QStringLiteral("sm")), 0, 0);
    layout->addWidget(m_sections);
    layout->addWidget(m_pages, 1);
}

void HelpView::setAdvancedMode(bool advanced)
{
    // The section is taken out of the list rather than greyed out: Simple mode does not have
    // destructive or expert things sitting there disabled (docs/01).
    const int consoleRow = 2;
    QListWidgetItem *item = m_sections->item(consoleRow);
    if (item)
        item->setHidden(!advanced);
    if (!advanced && m_sections->currentRow() == consoleRow)
        m_sections->setCurrentRow(0);
}

void HelpView::showError(const QString &query)
{
    m_sections->setCurrentRow(1);
    m_errors->search(query);
}

} // namespace gitease::ui
