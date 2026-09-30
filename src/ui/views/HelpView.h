#pragma once

#include <QWidget>

class QStackedWidget;

namespace gitease::ui {

class ErrorLibraryView;
class SegmentedToggle;

/// The Help section: a plain-language guide and the searchable list of every problem GitEase can
/// report, on raised cards (docs/ui/05 §6). The Git console is a section of its own.
class HelpView final : public QWidget {
    Q_OBJECT
public:
    explicit HelpView(QWidget *parent = nullptr);

    /// Shows the error list with `query` filled in (e.g. a code from an error message).
    void showError(const QString &query);

private:
    SegmentedToggle *m_switch;
    QStackedWidget *m_pages;
    ErrorLibraryView *m_errors;
};

} // namespace gitease::ui
