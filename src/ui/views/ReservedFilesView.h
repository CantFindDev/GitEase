#pragma once

#include <QWidget>

class QVBoxLayout;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::platform {
class IPlatform;
}

namespace gitease::ui {

class EmptyState;

/// The Reserved files section (docs/ui/05 §7): every reservation in the project, the person's own
/// first with Give it back, other people's with who holds them. GitEase never forces a reservation
/// open, so other people's rows have no button.
class ReservedFilesView final : public QWidget {
    Q_OBJECT
public:
    explicit ReservedFilesView(core::IGitBackend &backend, const platform::IPlatform &platform, QWidget *parent = nullptr);

private:
    /// Rebuilds the groups from the project's reservations.
    void rebuild();

    core::IGitBackend &m_backend;
    const platform::IPlatform &m_platform;
    QWidget *m_scroll;
    QWidget *m_list;
    QVBoxLayout *m_rows;
    EmptyState *m_empty;
};

} // namespace gitease::ui
