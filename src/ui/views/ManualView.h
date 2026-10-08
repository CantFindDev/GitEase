#pragma once

#include "core/manual/Manual.h"

#include <QHash>
#include <QWidget>

class QLabel;
class QTextBrowser;
class QTreeWidget;
class QTreeWidgetItem;

namespace gitease::ui {

class PillButton;
class SearchField;

/// Help → Documentation: the whole manual (resources/manual/<language>/), its categories and topics on
/// the left with a search over every page, the chosen page on the right with Previous and Next. Links
/// written as topic:<category>/<topic> open that page; web links open in the browser.
class ManualView final : public QWidget {
    Q_OBJECT
public:
    explicit ManualView(QWidget *parent = nullptr);

    /// Shows the topic `id` ("team/sync"); false when the manual has none by that id.
    bool showTopic(const QString &id);
    /// The topic shown now.
    QString currentTopic() const { return m_current; }

private:
    /// Reads the manual again in the current language and shows the same page.
    void reload();
    /// Fills the list with the topics matching the search, by category.
    void fillList(const QString &query);
    /// Opens what a link in a page points at.
    void follow(const QUrl &url);

    QList<core::ManualCategory> m_categories;
    QHash<QString, QString> m_texts; ///< every topic's Markdown, for the search
    QString m_current;
    SearchField *m_search;
    QTreeWidget *m_list;
    QTextBrowser *m_page;
    QLabel *m_where;
    PillButton *m_previous;
    PillButton *m_next;
};

} // namespace gitease::ui
