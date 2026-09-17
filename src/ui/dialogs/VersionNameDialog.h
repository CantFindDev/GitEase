#pragma once

#include <QDialog>

class QDialogButtonBox;
class QLabel;
class QLineEdit;

namespace gitease::ui {

// Asks for a version name and shows the name it will actually get ("Cover ideas" -> "Cover-ideas").
class VersionNameDialog final : public QDialog {
    Q_OBJECT
public:
    VersionNameDialog(const QString &title, const QString &message, const QString &suggestion,
                      const QString &acceptText, QWidget *parent = nullptr);

    QString name() const; // as typed; the backend cleans it the same way the preview does

    // Convenience: returns the typed name, or an empty string if cancelled.
    static QString ask(QWidget *parent, const QString &title, const QString &message, const QString &suggestion,
                       const QString &acceptText);

private:
    void updatePreview();

    QLineEdit *m_name;
    QLabel *m_preview;
    QDialogButtonBox *m_buttons;
};

} // namespace gitease::ui
