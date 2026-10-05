#pragma once

#include "core/model/SnapshotTags.h"

#include <QWidget>

namespace gitease::ui {

/// A snapshot's tags in a row, then the small round (+) that changes them; clicking anywhere on it
/// asks for the tag picker.
class TagStrip final : public QWidget {
    Q_OBJECT
public:
    explicit TagStrip(QWidget *parent = nullptr);

    void setTags(const QList<core::TagDefinition> &tags);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    /// The strip was clicked or activated with the keys; `globalRect` is where it sits on screen.
    void pickRequested(const QRect &globalRect);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    /// Where the (+) sits: after the last tag that fits.
    QRect addButtonRect() const;
    /// The tags and the (+) together: clicking anywhere on them opens the picker.
    QRect tagsArea() const;

    QList<core::TagDefinition> m_tags;
    bool m_overAdd = false;
};

} // namespace gitease::ui
