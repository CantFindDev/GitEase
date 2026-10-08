#include "ui/views/ManualView.h"

#include "core/i18n/Localization.h"
#include "core/resources/ResourcePaths.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

constexpr int kTopicRole = Qt::UserRole + 1;

/// How a page reads: headings from the type scale, tables with lines between cells.
QString pageStyle()
{
    const QString line = themeColor(QStringLiteral("color.line.subtle")).name();
    return QStringLiteral("h1 { font-size: %1pt; margin-bottom: %4px; } h2 { font-size: %2pt; margin-top: %5px; } "
                          "code { font-family: '%3'; } "
                          "table { border-collapse: collapse; margin-top: %4px; } "
                          "th, td { border: 1px solid %6; padding: 4px 8px; } th { font-weight: 600; }")
        .arg(themeFont(QStringLiteral("hero")).pointSizeF())
        .arg(themeFont(QStringLiteral("title")).pointSizeF())
        .arg(themeMonoFont(QStringLiteral("md")).family())
        .arg(themeSpace(QStringLiteral("sm")))
        .arg(themeSpace(QStringLiteral("lg")))
        .arg(line);
}

/// A manual page: Markdown whose pictures (images/<name>.png beside the pages) are scaled to the width
/// there is, kept sharp on high-density screens, and drawn with a thin outline like a card.
class ManualPage final : public QTextBrowser {
public:
    using QTextBrowser::QTextBrowser;

    /// Pictures are looked for in `language`'s folder first, then in English.
    void setLanguage(const QString &language) { m_language = language; }
    /// Shows `markdown`, reading its pictures again at the current width.
    void showMarkdown(const QString &markdown)
    {
        m_markdown = markdown;
        m_shownWidth = viewport()->width();
        document()->clear();
        setMarkdown(markdown);
    }

protected:
    QVariant loadResource(int type, const QUrl &name) override
    {
        if (type != QTextDocument::ImageResource || name.scheme() == QLatin1StringView("http") || name.scheme() == QLatin1StringView("https"))
            return QTextBrowser::loadResource(type, name);
        QImage image;
        for (const QString &language : {m_language, QStringLiteral("en")}) {
            const QString path = core::ResourcePaths::file(QStringLiteral("manual/%1/%2").arg(language, name.path()));
            if (!path.isEmpty() && image.load(path))
                break;
        }
        if (image.isNull())
            return {};
        // At most the width there is, never larger than the picture was taken (it is taken at 1.5×).
        const qreal ratio = devicePixelRatioF();
        const int room = std::max(200, viewport()->width() - 2 * int(document()->documentMargin()) - 24);
        const int logical = std::min(room, int(image.width() / 1.5));
        QImage scaled = image.scaledToWidth(int(logical * ratio), Qt::SmoothTransformation);
        scaled.setDevicePixelRatio(ratio);
        QPainter painter(&scaled);
        painter.setPen(QPen(themeColor(QStringLiteral("color.line.subtle")), ratio));
        painter.drawRect(QRectF(scaled.rect()).adjusted(ratio / 2, ratio / 2, -ratio / 2, -ratio / 2));
        painter.end();
        return scaled;
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QTextBrowser::resizeEvent(event);
        // Pictures follow the width; reading them again only when it really changed.
        if (!m_markdown.isEmpty() && m_markdown.contains(QLatin1StringView("](images/"))
            && std::abs(viewport()->width() - m_shownWidth) > 24) {
            const int scroll = verticalScrollBar()->value();
            showMarkdown(m_markdown);
            verticalScrollBar()->setValue(scroll);
        }
    }

private:
    QString m_language = QStringLiteral("en");
    QString m_markdown;
    int m_shownWidth = 0;
};

} // namespace

ManualView::ManualView(QWidget *parent)
    : QWidget(parent)
    , m_search(new SearchField(core::L(QStringLiteral("manual.search")), this))
    , m_list(new QTreeWidget(this))
    , m_page(new ManualPage(this))
    , m_where(new QLabel(this))
    , m_previous(new PillButton(core::L(QStringLiteral("manual.previous")), PillButton::Variant::Ghost, this))
    , m_next(new PillButton(core::L(QStringLiteral("manual.next")), PillButton::Variant::Ghost, this))
{
    m_list->setHeaderHidden(true);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setRootIsDecorated(true);
    m_list->setIndentation(themeSpace(QStringLiteral("md")));
    m_list->setAccessibleName(core::L(QStringLiteral("manual.contents")));
    m_list->viewport()->setAutoFillBackground(false);
    connect(m_list, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item) {
        if (item && !item->data(0, kTopicRole).toString().isEmpty())
            showTopic(item->data(0, kTopicRole).toString());
    });
    connect(m_list, &QTreeWidget::itemClicked, this, [](QTreeWidgetItem *item) {
        if (item && item->childCount() > 0)
            item->setExpanded(!item->isExpanded());
    });
    connect(m_search, &SearchField::searchChanged, this, &ManualView::fillList);

    m_page->setOpenLinks(false);
    m_page->setFrameShape(QFrame::NoFrame);
    m_page->viewport()->setAutoFillBackground(false);
    connect(m_page, &QTextBrowser::anchorClicked, this, &ManualView::follow);

    m_where->setFont(themeFont(QStringLiteral("sm")));
    m_where->setForegroundRole(QPalette::PlaceholderText);
    const auto step = [this](int by) {
        const QList<core::ManualTopic> topics = core::Manual::allTopics(m_categories);
        for (int i = 0; i < topics.size(); ++i) {
            if (topics.at(i).id == m_current && i + by >= 0 && i + by < topics.size()) {
                showTopic(topics.at(i + by).id);
                return;
            }
        }
    };
    connect(m_previous, &QPushButton::clicked, this, [step] { step(-1); });
    connect(m_next, &QPushButton::clicked, this, [step] { step(1); });

    auto *left = new QVBoxLayout;
    left->setSpacing(themeSpace(QStringLiteral("sm")));
    left->addWidget(m_search);
    left->addWidget(m_list, 1);
    auto *leftPane = new QWidget(this);
    leftPane->setLayout(left);
    left->setContentsMargins(0, 0, 0, 0);
    leftPane->setFixedWidth(Theme::instance().size(QStringLiteral("pane.railMin"), 260));

    auto *footer = new QHBoxLayout;
    footer->addWidget(m_previous);
    footer->addStretch(1);
    footer->addWidget(m_next);
    auto *right = new QVBoxLayout;
    right->setSpacing(themeSpace(QStringLiteral("sm")));
    right->addWidget(m_where);
    right->addWidget(m_page, 1);
    right->addLayout(footer);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("lg")));
    layout->addWidget(leftPane);
    layout->addLayout(right, 1);

    connect(&core::Localization::instance(), &core::Localization::changed, this, &ManualView::reload);
    connect(&Theme::instance(), &Theme::changed, this, [this] {
        m_page->document()->setDefaultStyleSheet(pageStyle());
        if (!m_current.isEmpty())
            static_cast<ManualPage *>(m_page)->showMarkdown(m_texts.value(m_current));
    });
    reload();
}

void ManualView::reload()
{
    const QString language = core::Localization::instance().language();
    static_cast<ManualPage *>(m_page)->setLanguage(language);
    m_categories = core::Manual::load(language);
    m_texts.clear();
    for (const core::ManualTopic &topic : core::Manual::allTopics(m_categories))
        m_texts.insert(topic.id, core::Manual::text(language, topic));
    m_page->document()->setDefaultStyleSheet(pageStyle());
    fillList(m_search->text());
    const QString wanted = m_current;
    m_current.clear();
    if (wanted.isEmpty() || !showTopic(wanted)) {
        const QList<core::ManualTopic> topics = core::Manual::allTopics(m_categories);
        if (!topics.isEmpty())
            showTopic(topics.first().id);
        else
            m_page->setMarkdown(core::L(QStringLiteral("manual.missing")));
    }
}

void ManualView::fillList(const QString &query)
{
    const QList<core::ManualTopic> found = core::Manual::search(m_categories, m_texts, query);
    m_list->blockSignals(true);
    m_list->clear();
    const int icon = Theme::instance().size(QStringLiteral("icon.sm"), 16);
    for (const core::ManualCategory &category : std::as_const(m_categories)) {
        QTreeWidgetItem *group = nullptr;
        for (const core::ManualTopic &topic : found) {
            if (topic.category != category.id)
                continue;
            if (!group) {
                group = new QTreeWidgetItem(m_list, {category.title});
                group->setIcon(0, QIcon(themeIconPixmap(category.icon, icon, QStringLiteral("color.text.muted"))));
                QFont bold = group->font(0);
                bold.setBold(true);
                group->setFont(0, bold);
                group->setFlags(Qt::ItemIsEnabled);
            }
            auto *item = new QTreeWidgetItem(group, {topic.title});
            item->setData(0, kTopicRole, topic.id);
            if (topic.id == m_current)
                m_list->setCurrentItem(item);
        }
    }
    m_list->expandAll();
    m_list->blockSignals(false);
    m_search->setMatchCount(query.trimmed().isEmpty() ? -1 : int(found.size()));
}

bool ManualView::showTopic(const QString &id)
{
    const core::ManualTopic *topic = core::Manual::find(m_categories, id);
    if (!topic)
        return false;
    if (id != m_current) {
        m_current = id;
        static_cast<ManualPage *>(m_page)->showMarkdown(m_texts.value(id));
        m_page->verticalScrollBar()->setValue(0);
    }
    for (const core::ManualCategory &category : std::as_const(m_categories)) {
        if (category.id == topic->category)
            m_where->setText(category.title);
    }
    const QList<core::ManualTopic> topics = core::Manual::allTopics(m_categories);
    m_previous->setEnabled(!topics.isEmpty() && topics.first().id != id);
    m_next->setEnabled(!topics.isEmpty() && topics.last().id != id);
    // The list follows, without starting another page change.
    m_list->blockSignals(true);
    for (QTreeWidgetItemIterator it(m_list); *it; ++it) {
        if ((*it)->data(0, kTopicRole).toString() == id) {
            m_list->setCurrentItem(*it);
            m_list->scrollToItem(*it);
        }
    }
    m_list->blockSignals(false);
    return true;
}

void ManualView::follow(const QUrl &url)
{
    if (url.scheme() == QLatin1StringView("topic")) {
        showTopic(url.path());
        return;
    }
    if (url.scheme() == QLatin1StringView("http") || url.scheme() == QLatin1StringView("https"))
        QDesktopServices::openUrl(url);
}

} // namespace gitease::ui
