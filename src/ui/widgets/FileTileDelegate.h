#pragma once

#include <QStyledItemDelegate>

namespace gitease::ui {

/// Paints a file list as a grid of picture tiles (the Changed files "Pictures" view): a card with
/// the file's thumbnail or kind icon, its name, and under it the tick box and its change mark. The
/// tile side comes from setTileSide; clicking the tick box ticks the file without selecting it.
class FileTileDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit FileTileDelegate(QObject *parent = nullptr);

    /// The picture's side in logical pixels; the tile adds room for the name and marks under it.
    void setTileSide(int side) { m_side = side; }
    int tileSide() const { return m_side; }
    /// Where the files live, for their thumbnails; empty shows kind icons only.
    void setRepositoryRoot(const QString &root) { m_root = root; }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

protected:
    bool editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option,
                     const QModelIndex &index) override;

private:
    /// The tick box's place inside a tile drawn at `tile`.
    QRect tickRect(const QRect &tile) const;

    int m_side = 128;
    QString m_root;
    mutable bool m_listening = false;
};

} // namespace gitease::ui
