#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

namespace gitease::ui {

// "What does this error mean?": search every known problem by code (GE-408), by words, or by pasting
// the message you got. Shows the plain explanation, what to do, and git's own wording to search online.
class ErrorLibraryView final : public QWidget {
    Q_OBJECT
public:
    explicit ErrorLibraryView(QWidget *parent = nullptr);

    // Fills the search box (e.g. with a code from an error dialog) and shows the best match.
    void search(const QString &text);

private:
    void updateResults();
    void showEntry(int row);

    QLineEdit *m_query;
    QListWidget *m_results;
    QLabel *m_count;
    QLabel *m_title;
    QLabel *m_code;
    QLabel *m_message;
    QLabel *m_suggestion;
    QLabel *m_phrases;
    QPushButton *m_searchOnline;
    QStringList m_codes; // per result row
};

} // namespace gitease::ui
