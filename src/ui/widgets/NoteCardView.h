#pragma once

#include "core/notes/Notes.h"

#include <QColor>
#include <QWidget>

namespace gitease::ui {

/// One note as a widget: the rail's compact message card (NoteCard), as tall as its message
/// needs at the width it is given. For places that list a few notes in a layout.
class NoteCardView final : public QWidget {
    Q_OBJECT
public:
    NoteCardView(const core::Note &note, const QString &email, const QColor &accent, QWidget *parent = nullptr);

    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    /// A click on a "#file" reference follows it (NoteLinks); the pointer turns into a hand over one.
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;

private:
    core::Note m_note;
    QString m_email;
    QColor m_accent;
};

} // namespace gitease::ui
