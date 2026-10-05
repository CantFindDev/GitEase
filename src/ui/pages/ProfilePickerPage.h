#pragma once

#include <QWidget>

class QLabel;
class QSpacerItem;
class QVBoxLayout;

namespace gitease::ui {

class PillButton;

/// "Who's working?" (docs/08): every profile as a big round picture with its name, Netflix-style,
/// and one to add a new profile. Shown at every start (unless Settings turned that off) and from
/// "Switch profile…" at any time. Each profile's pencil edits it and its ✕ deletes it (not the one
/// in use); right-click offers the same.
class ProfilePickerPage final : public QWidget {
    Q_OBJECT
public:
    explicit ProfilePickerPage(QWidget *parent = nullptr);

    /// Reads the profiles again and shows Back only when `canGoBack` (opened from a project).
    void refresh(bool canGoBack);

signals:
    /// A profile was chosen.
    void chosen(const QString &id);
    void addRequested();
    void editRequested(const QString &id);
    void deleteRequested(const QString &id);
    /// Back to what was there before, nothing changed.
    void backRequested();

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    /// Reads every sentence from the wording files.
    void applyWording();
    /// Builds a tile per profile and the Add tile.
    void buildTiles();
    /// Puts the tiles in centred rows of as many as fit.
    void placeTiles();

    QLabel *m_title;
    QLabel *m_subtitle;
    QWidget *m_tiles;
    QVBoxLayout *m_rows; ///< one centred row of tiles per line
    QList<QWidget *> m_tileList;
    int m_columns = 0;
    QSpacerItem *m_titleGap = nullptr;
    QSpacerItem *m_tilesGap = nullptr;
    PillButton *m_back;
    QWidget *m_content;
    double m_scale = 1.0;
};

} // namespace gitease::ui
