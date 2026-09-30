#pragma once

#include "core/model/Selection.h"

#include <QObject>

namespace gitease::ui {

/// What is selected in one project tab (docs/ui/03 §4): the rail item and the file the Inspector
/// shows. Screens tell it what the person picked and read it back when they load, so a file stays
/// chosen while moving between Changed files and the snapshots that also touched it.
class StudioSelection final : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    const core::RailItem &item() const { return m_item; }
    const core::FileSelection &file() const { return m_file; }

    void setItem(const core::RailItem &item);
    void setFile(const core::FileSelection &file);

signals:
    void itemChanged();
    void fileChanged();

private:
    core::RailItem m_item;
    core::FileSelection m_file;
};

} // namespace gitease::ui
