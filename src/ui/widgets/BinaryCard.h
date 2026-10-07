#pragma once

#include <QWidget>

class QLabel;

namespace gitease::ui {

class PillButton;

/// A calm card for a file GitEase cannot draw (docs/ui/06 §3): a big picture of it or its kind's
/// icon, what kind of file it is, its sizes, a sentence when there is something to say, and Open.
class BinaryCard final : public QWidget {
    Q_OBJECT
public:
    explicit BinaryCard(QWidget *parent = nullptr);

    /// Shows one file. `iconName` is its kind's registry icon, `note` a sentence under the sizes
    /// (empty for none), and `canOpen` whether the file exists to be opened.
    void showFile(const QString &iconName, const QString &kind, const QString &sizes, const QString &note,
                  bool canOpen);
    /// Shows `picture` instead of the kind's icon; a null pixmap puts the icon back.
    void setPicture(const QPixmap &picture);
    /// Names the file's kind more exactly once it is known (an Unreal level rather than an asset);
    /// the icon changes only while no picture is shown.
    void setKind(const QString &iconName, const QString &kind);

signals:
    /// The Open button was pressed.
    void openRequested();

private:
    QLabel *m_picture;
    QLabel *m_kind;
    QLabel *m_sizes;
    QLabel *m_note;
    PillButton *m_open;
    QString m_iconName;
    bool m_hasPicture = false;
};

} // namespace gitease::ui
