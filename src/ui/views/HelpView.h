#pragma once

#include <QWidget>

class QListWidget;
class QStackedWidget;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

class ErrorLibraryView;

// "Help" tab: a plain-language guide, the searchable list of every problem GitEase can report, and a
// Git command console for people who know Git.
class HelpView final : public QWidget {
    Q_OBJECT
public:
    explicit HelpView(core::IGitBackend &backend, QWidget *parent = nullptr);

    // Shows the error list with `query` filled in (e.g. a code from an error message).
    void showError(const QString &query);

    // The Git console belongs to Advanced mode (docs/01): a prompt that runs real Git commands is
    // not something Simple mode offers at all.
    void setAdvancedMode(bool advanced);

private:
    QListWidget *m_sections;
    QStackedWidget *m_pages;
    ErrorLibraryView *m_errors;
};

} // namespace gitease::ui
