#include "ui/views/HelpView.h"

#include "core/i18n/Localization.h"
#include "ui/components/Inputs.h"
#include "ui/components/Labels.h"
#include "ui/theme/Theme.h"
#include "ui/views/ActionLogView.h"
#include "ui/views/ErrorLibraryView.h"
#include "ui/views/ManualView.h"

#include <QStackedWidget>
#include <QVBoxLayout>

namespace gitease::ui {

HelpView::HelpView(const core::RepositoryState &state, QWidget *parent)
    : QWidget(parent)
    , m_switch(new SegmentedToggle(this))
    , m_pages(new QStackedWidget(this))
    , m_errors(new ErrorLibraryView(this))
    , m_manual(new ManualView(this))
{
    auto *header = new PaneHeader(QStringLiteral("help"), core::L(QStringLiteral("project.help")), this);
    m_switch->addOption(QStringLiteral("help"), core::L(QStringLiteral("help.documentation")));
    m_switch->addOption(QStringLiteral("search"), core::L(QStringLiteral("help.whatDoesErrorMeanQuestion")));
    m_switch->addOption(QStringLiteral("log"), core::L(QStringLiteral("help.whatGiteaseDid")));
    m_switch->setAccessibleName(core::L(QStringLiteral("help.switcherName")));
    m_switch->setToolTip(core::L(QStringLiteral("help.shortGuidePlainWords")));
    header->addAction(m_switch);

    m_pages->addWidget(m_manual);
    m_pages->addWidget(m_errors);
    m_pages->addWidget(new ActionLogView(state, this));
    connect(m_switch, &SegmentedToggle::currentIndexChanged, m_pages, &QStackedWidget::setCurrentIndex);

    auto *card = new Card(this);
    auto *cardLayout = new QVBoxLayout(card);
    const int pad = themeSpace(QStringLiteral("lg"));
    cardLayout->setContentsMargins(pad, pad, pad, pad);
    cardLayout->addWidget(m_pages);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
    layout->addWidget(header);
    layout->addWidget(card, 1);
}

void HelpView::showTopic(const QString &id)
{
    m_switch->setCurrentIndex(0);
    m_manual->showTopic(id);
}

void HelpView::showError(const QString &query)
{
    m_switch->setCurrentIndex(1);
    m_errors->search(query);
}

} // namespace gitease::ui
