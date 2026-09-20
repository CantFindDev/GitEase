#include "ui/views/ErrorLibraryView.h"
#include "core/i18n/Localization.h"

#include "core/errors/ErrorCatalog.h"

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>

namespace gitease::ui {

ErrorLibraryView::ErrorLibraryView(QWidget *parent)
    : QWidget(parent)
    , m_query(new QLineEdit(this))
    , m_results(new QListWidget(this))
    , m_count(new QLabel(this))
    , m_title(new QLabel(this))
    , m_code(new QLabel(this))
    , m_message(new QLabel(this))
    , m_suggestion(new QLabel(this))
    , m_phrases(new QLabel(this))
    , m_searchOnline(new QPushButton(core::L(QStringLiteral("errorLibrary.searchWeb")), this))
{
    m_query->setPlaceholderText(core::L(QStringLiteral("errorLibrary.typeErrorCodeLikeGeFew")));
    m_query->setClearButtonEnabled(true);
    QFont queryFont = m_query->font();
    queryFont.setPointSizeF(queryFont.pointSizeF() * 1.1);
    m_query->setFont(queryFont);
    connect(m_query, &QLineEdit::textChanged, this, &ErrorLibraryView::updateResults);

    m_count->setForegroundRole(QPalette::PlaceholderText);
    connect(m_results, &QListWidget::currentRowChanged, this, &ErrorLibraryView::showEntry);

    QFont titleFont = m_title->font();
    titleFont.setBold(true);
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.3);
    m_title->setFont(titleFont);
    m_code->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_code->setForegroundRole(QPalette::PlaceholderText);
    for (QLabel *label : {m_title, m_message, m_suggestion, m_phrases}) {
        label->setWordWrap(true);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    }
    m_suggestion->setTextFormat(Qt::RichText);
    m_phrases->setTextFormat(Qt::RichText);
    m_searchOnline->setToolTip(core::L(QStringLiteral("errorLibrary.opensWebBrowserSearchProblem")));
    connect(m_searchOnline, &QPushButton::clicked, this, [this] {
        const int row = m_results->currentRow();
        const core::ErrorEntry *entry = row >= 0 && row < m_codes.size() ? core::ErrorCatalog::find(m_codes[row]) : nullptr;
        if (!entry)
            return;
        const QString words = entry->phrases.isEmpty() ? entry->title() : entry->phrases.first();
        QUrl url(QStringLiteral("https://duckduckgo.com/"));
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("q"), QStringLiteral("git \"%1\"").arg(words));
        url.setQuery(query);
        QDesktopServices::openUrl(url);
    });

    auto *details = new QWidget(this);
    auto *detailsLayout = new QVBoxLayout(details);
    detailsLayout->addWidget(m_title);
    detailsLayout->addWidget(m_code);
    detailsLayout->addSpacing(8);
    detailsLayout->addWidget(m_message);
    detailsLayout->addSpacing(8);
    detailsLayout->addWidget(m_suggestion);
    detailsLayout->addSpacing(8);
    detailsLayout->addWidget(m_phrases);
    auto *searchRow = new QHBoxLayout;
    searchRow->addWidget(m_searchOnline);
    searchRow->addStretch();
    detailsLayout->addLayout(searchRow);
    detailsLayout->addStretch();
    auto *scroll = new QScrollArea(this);
    scroll->setWidget(details);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    auto *left = new QWidget(this);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->addWidget(m_count);
    leftLayout->addWidget(m_results, 1);

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(left);
    splitter->addWidget(scroll);
    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 3);
    splitter->setChildrenCollapsible(false);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_query);
    layout->addWidget(splitter, 1);
    updateResults();
}

void ErrorLibraryView::search(const QString &text)
{
    m_query->setText(text);
}

void ErrorLibraryView::updateResults()
{
    const QString text = m_query->text().trimmed();
    QList<const core::ErrorEntry *> found;
    // A pasted git message: the entry it would be translated to comes first.
    if (const core::ErrorEntry *pasted = core::ErrorCatalog::match(text))
        found.append(pasted);
    for (const core::ErrorEntry *entry : core::ErrorCatalog::search(text)) {
        if (!found.contains(entry))
            found.append(entry);
    }

    m_results->clear();
    m_codes.clear();
    for (const core::ErrorEntry *entry : std::as_const(found)) {
        m_results->addItem(QStringLiteral("%1   %2\n%3").arg(entry->code, entry->title(), entry->topicName()));
        m_codes.append(entry->code);
    }
    m_count->setText(found.isEmpty() ? core::L(QStringLiteral("errorLibrary.nothingFoundTryFewerWordsPaste"))
                     : found.size() == 1 ? core::L(QStringLiteral("errorLibrary.problem"))
                                         : core::L(QStringLiteral("errorLibrary.countProblems"), {{QStringLiteral("count"), found.size()}}));
    if (!found.isEmpty())
        m_results->setCurrentRow(0);
    else
        showEntry(-1);
}

void ErrorLibraryView::showEntry(int row)
{
    const core::ErrorEntry *entry = row >= 0 && row < m_codes.size() ? core::ErrorCatalog::find(m_codes[row]) : nullptr;
    m_searchOnline->setVisible(entry != nullptr);
    if (!entry) {
        m_title->clear();
        m_code->clear();
        m_message->clear();
        m_suggestion->clear();
        m_phrases->clear();
        return;
    }
    m_title->setText(entry->title());
    m_code->setText(core::L(QStringLiteral("errorLibrary.errorCodeCodeTopic"), {{QStringLiteral("code"), entry->code}, {QStringLiteral("topic"), entry->topic}}));
    m_message->setText(entry->message());
    m_suggestion->setText(core::L(QStringLiteral("errorLibrary.bWhatDoBBrSuggestion"), {{QStringLiteral("suggestion"), entry->suggestion().toHtmlEscaped()}}));
    if (entry->phrases.isEmpty()) {
        m_phrases->clear();
    } else {
        QStringList items;
        for (const QString &phrase : entry->phrases)
            items.append(QStringLiteral("<code>%1</code>").arg(phrase.toHtmlEscaped()));
        m_phrases->setText(core::L(QStringLiteral("errorLibrary.bGitsOwnWordsProblemB"), {{QStringLiteral("words"), items.join(QStringLiteral(", "))}}));
    }
}

} // namespace gitease::ui
