#pragma once

#include <QStyledItemDelegate>

namespace gitease::ui {

/// Paints a file's versions list (docs/ui/06 §4) the way Anchorpoint does: a row with each person's
/// picture and name above their versions, then one card per version (time, then title) beside a
/// coloured change mark on a line that joins them, with the version's thumbnail when it has one.
class FileVersionDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    /// What a row is, in KindRole.
    enum class RowKind { Now, Person, Version };
    enum Role {
        KindRole = Qt::UserRole + 40, ///< RowKind
        ChangeRole,                   ///< core::ChangeKind of a Version (or of Now when ChangedRole)
        ChangedRole,                  ///< Now only: the file differs from its last saved version
        WhenRole,                     ///< the time line of a card, or a person's newest time
        EmailRole,                    ///< a Person row's email, for their picture
        HistoryRole,                  ///< a Version row's index into the history; -1 for Now
    };

    explicit FileVersionDelegate(QObject *parent = nullptr);

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
};

} // namespace gitease::ui
