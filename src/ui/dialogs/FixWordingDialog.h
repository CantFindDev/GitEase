#pragma once

#include "core/model/Snapshot.h"
#include "core/model/SnapshotTags.h"

#include <QDialog>

class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

namespace gitease::ui {

/// "Fix the wording" for a snapshot not uploaded yet (docs/03, Case A): its tag, title and
/// description, prefilled. The tag's scope and breaking mark are kept as they were.
class FixWordingDialog final : public QDialog {
    Q_OBJECT
public:
    FixWordingDialog(const core::Snapshot &snapshot, QWidget *parent = nullptr);

    /// The new whole message, composed like the Save box composes one.
    QString message() const;

private:
    core::TaggedTitle m_original;
    QComboBox *m_tag;
    QLineEdit *m_title;
    QPlainTextEdit *m_description;
    QPushButton *m_confirm;
};

} // namespace gitease::ui
