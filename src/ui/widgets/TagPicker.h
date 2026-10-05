#pragma once

#include "core/model/SnapshotTags.h"

#include <QComboBox>
#include <QStringList>
#include <QWidget>

#include <functional>
#include <optional>

class QMenu;

namespace gitease::core {
class IGitBackend;
class RepositoryState;
struct Snapshot;
}
class QVBoxLayout;

namespace gitease::ui {

class PopupPanel;

/// Shows `ids` as `snapshot`'s tags at once and saves them behind; a failed save puts back
/// `before` (the tags it had, or what the state shows now when not given) and explains why in a
/// window over `parent`.
void applySnapshotTags(QWidget *parent, core::IGitBackend &backend, core::RepositoryState &state, const core::Snapshot &snapshot,
                       const QStringList &ids, const std::optional<QStringList> &before = std::nullopt);

/// Opens the tag picker for `snapshot` under `globalAnchor`: every tick shows at once wherever the
/// snapshot's tags are shown, and the tags are saved once, when the picker closes.
void pickSnapshotTags(QWidget *owner, const QRect &globalAnchor, core::IGitBackend &backend, core::RepositoryState &state,
                      const core::Snapshot &snapshot);

/// Adds the palette's colours to `menu` as a choice, `current` ticked, then "Custom colour…".
/// `chosen` gets a palette key or "#RRGGBB"; the custom colour is asked for after the menu closes.
void addColorChoices(QMenu *menu, const QString &current, QWidget *dialogParent, std::function<void(const QString &)> chosen);

/// A drop-down whose list opens as the tag picker does: a filter, then each choice as a coloured
/// chip with a tick on the chosen one. An item without a colour (Qt::UserRole + 1) shows as plain words.
class ChipComboBox final : public QComboBox {
    Q_OBJECT
public:
    /// The role holding an item's QColor.
    static constexpr int ColorRole = Qt::UserRole + 1;

    using QComboBox::QComboBox;

    /// The words in the list's filter field.
    void setFilterPlaceholder(const QString &text) { m_placeholder = text; }

    void showPopup() override;

private:
    QString m_placeholder;
};

/// The drop-down for a snapshot's tags, like a task board's: a filter, every tag of the project
/// ticked or not, a ⋯ on each to rename it, delete it or change its colour, a "Create" row for a
/// new one and Clear. Changes are reported when it closes.
class TagPicker final : public QWidget {
    Q_OBJECT
public:
    /// Called with the ticked tag ids when they changed.
    using Chosen = std::function<void(const QStringList &)>;
    /// Called with the whole list when a tag was created, renamed, recoloured or deleted.
    using Edited = std::function<void(const QList<core::TagDefinition> &)>;

    /// Opens the picker under `globalAnchor` (a place inside `owner`). `previewed`, when given, gets
    /// the ticked ids at every tick, untick or Clear, so they can show before they are saved.
    static void open(QWidget *owner, const QRect &globalAnchor, const QList<core::TagDefinition> &definitions,
                     const QStringList &selected, Chosen chosen, Edited edited, Chosen previewed = {});

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    TagPicker(PopupPanel *panel, const QList<core::TagDefinition> &definitions, const QStringList &selected, Chosen chosen,
              Edited edited, Chosen previewed);

    /// Shows the tags matching the filter, and the Create row when no tag has that exact name.
    void refill();
    /// Ticks or unticks `id`.
    void toggle(const QString &id);
    /// Opens the ⋯ menu of `id` at `globalPosition`.
    void showMenu(const QString &id, const QPoint &globalPosition);
    /// Adds a tag named `name`, ticked.
    void create(const QString &name);
    /// Adds a ticked tag with a placeholder name and opens that name for typing.
    void addAndName();
    /// Reports what changed; runs once, when the panel closes.
    void finish();
    /// Hands the ticked ids to the preview callback, if there is one.
    void preview();

    class Row;

    PopupPanel *m_panel;
    QVBoxLayout *m_rows;
    QList<Row *> m_rowWidgets; ///< the tag rows shown now, for ticking and renaming in place
    QList<core::TagDefinition> m_definitions;
    QStringList m_selected;
    QStringList m_selectedAtStart;
    bool m_edited = false;
    QString m_filter;
    Chosen m_chosen;
    Edited m_editedCallback;
    Chosen m_previewed;
};

} // namespace gitease::ui
