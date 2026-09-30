#include "ui/shell/StudioSelection.h"

namespace gitease::ui {

void StudioSelection::setItem(const core::RailItem &item)
{
    if (item == m_item)
        return;
    m_item = item;
    emit itemChanged();
}

void StudioSelection::setFile(const core::FileSelection &file)
{
    if (file == m_file)
        return;
    m_file = file;
    emit fileChanged();
}

} // namespace gitease::ui
