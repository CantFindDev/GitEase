#pragma once

#include <QWidget>

class QLabel;
class QTabWidget;

namespace gitease::core {
class IGitBackend;
class RepositoryState;
}
namespace gitease::platform {
class IPlatform;
}

namespace gitease::ui {

class ChangesView;
class TimelineView;

// The open project: its name, and tabs for the current changes and the timeline.
class RepositoryPage final : public QWidget {
    Q_OBJECT
public:
    RepositoryPage(core::IGitBackend &backend, const platform::IPlatform &platform, QWidget *parent = nullptr);

private:
    void onOpened();
    void updateTabTitles();

    core::RepositoryState &m_state;
    QLabel *m_projectName;
    QLabel *m_projectPath;
    QTabWidget *m_tabs;
    ChangesView *m_changes;
    TimelineView *m_timeline;
};

} // namespace gitease::ui
