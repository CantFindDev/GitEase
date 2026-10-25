#pragma once

#include <QDialog>
#include <QString>

namespace gitease::ui {

/// Help → Sample projects… (docs/07): ready-made projects to play with and learn from, each on a card
/// with what it holds and a way to make a copy of it. Says which one was chosen; making it is the window's.
class SampleProjectsDialog final : public QDialog {
    Q_OBJECT
public:
    explicit SampleProjectsDialog(QWidget *parent = nullptr);

    /// The id of the sample whose Make a copy was pressed, or empty.
    QString chosen() const { return m_chosen; }

private:
    QString m_chosen;
};

} // namespace gitease::ui
