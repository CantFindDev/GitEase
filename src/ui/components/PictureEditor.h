#pragma once

#include <QPixmap>
#include <QWidget>

#include <functional>

namespace gitease::ui {

/// A profile picture drawn live (so a GIF moves), which can also be how it is changed: with
/// `editable` it darkens on hover and shows a pencil, like other apps' profile pictures, and a click
/// (or right-click, Enter, Space) calls onEdit.
class PictureEditor final : public QWidget {
public:
    explicit PictureEditor(QWidget *parent = nullptr);

    std::function<void()> onEdit;

    /// Shows `picture` for `name` / `email` (their initials when it is null), `side` wide.
    void show(const QString &name, const QString &email, const QPixmap &picture, int side, bool editable);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool event(QEvent *event) override;

private:
    QString m_name;
    QString m_email;
    QPixmap m_picture;
    bool m_editable = false;
};

} // namespace gitease::ui
