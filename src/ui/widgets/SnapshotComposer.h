#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

namespace gitease::ui {

// What you write about a snapshot, and the "Save snapshot" button, under the changed files.
//
// A title and a description are two separate fields on purpose (docs/03): the title is the one
// line that appears in History and on a card in the graph, and the description is the room to
// explain. They go to Git as its own subject and body, separated by a blank line.
class SnapshotComposer final : public QWidget {
    Q_OBJECT
public:
    explicit SnapshotComposer(QWidget *parent = nullptr);

    void setFileCounts(int chosen, int total);
    void setSaving(bool saving);

    // Empties both fields, after a snapshot was saved.
    void clearMessage();

    // The whole description as Git stores it: the title, then a blank line and the rest when
    // there is one. Empty when no title has been written.
    QString message() const;

    QString title() const;
    QString description() const;

signals:
    void saveRequested(const QString &message);
    void putAsideRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void updateButton();

    QLabel *m_counts;
    QLineEdit *m_title;
    QPlainTextEdit *m_description;
    QPushButton *m_save;
    QPushButton *m_putAside;
    int m_chosen = 0;
    int m_total = 0;
    bool m_saving = false;
};

} // namespace gitease::ui
