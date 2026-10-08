#pragma once

#include <QWidget>

class QStackedWidget;

namespace gitease::core {
class RepositoryState;
}

namespace gitease::ui {

class ErrorLibraryView;
class ManualView;
class SegmentedToggle;

/// The Help section: a plain-language guide and the searchable list of every problem GitEase can
/// report, and what GitEase did in this project, on raised cards (docs/ui/05 §6). The Git console
/// is a section of its own.
class HelpView final : public QWidget {
    Q_OBJECT
public:
    explicit HelpView(const core::RepositoryState &state, QWidget *parent = nullptr);

    /// Shows the error list with `query` filled in (e.g. a code from an error message).
    void showError(const QString &query);
    /// Opens the manual at the topic `id` ("team/sync").
    void showTopic(const QString &id);

private:
    SegmentedToggle *m_switch;
    QStackedWidget *m_pages;
    ErrorLibraryView *m_errors;
    ManualView *m_manual;
};

} // namespace gitease::ui
