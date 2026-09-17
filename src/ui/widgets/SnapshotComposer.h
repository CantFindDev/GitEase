#pragma once

#include <QWidget>

class QLabel;
class QPlainTextEdit;
class QPushButton;

namespace gitease::ui {

// The message box and "Save snapshot" button under the changed files.
class SnapshotComposer final : public QWidget {
    Q_OBJECT
public:
    explicit SnapshotComposer(QWidget *parent = nullptr);

    void setFileCounts(int chosen, int total);
    void setSaving(bool saving);
    void clearMessage();
    QString message() const;

signals:
    void saveRequested(const QString &message);
    void putAsideRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void updateButton();

    QLabel *m_counts;
    QPlainTextEdit *m_message;
    QPushButton *m_save;
    QPushButton *m_putAside;
    int m_chosen = 0;
    int m_total = 0;
    bool m_saving = false;
};

} // namespace gitease::ui
