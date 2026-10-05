#pragma once

#include "core/preview/TextEditing.h"

#include <QDialog>

namespace gitease::core {
class IGitBackend;
}

class QFileSystemWatcher;
class QLabel;
class QLineEdit;
class QPushButton;

namespace gitease::ui {

class CodeEditor;
class NoticeBar;

/// The built-in editor for quick fixes to small text files (docs/07, In-house editor): line numbers,
/// colouring, find and replace, undo, an explicit Save and a warning when the file changes on disk.
/// Big, non-text and reserved files open read-only with "Open in external editor".
class TextEditorDialog final : public QDialog {
    Q_OBJECT
public:
    /// Opens `absolutePath`, shown as `displayPath`. `reservedBy` names someone else who reserved
    /// the file (docs/08); it then opens read-only.
    TextEditorDialog(const QString &absolutePath, const QString &displayPath, const QString &reservedBy,
                     QWidget *parent = nullptr);

    /// Whether the file was saved at least once, so the caller refreshes what it shows.
    bool savedAny() const { return m_savedAny; }

    void reject() override;

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    /// Reads the file from disk into the editor; read-only with the reason when it can't be edited.
    void load();
    /// Writes the editor's text back with the file's own line ends. False when writing failed.
    bool save();
    /// The file changed on disk: reloads it when nothing is unsaved here, otherwise asks.
    void onChangedOnDisk();
    /// Asks what to do with unsaved changes before closing; false means stay.
    bool mayClose();
    void showFind(bool withReplace);
    /// Marks every match of the find box as it is typed, counts them and moves to the nearest one.
    void findAsTyped(const QString &wanted);
    /// Moves to the next (or previous) match of the find box, wrapping round. False when there is none.
    bool findNext(bool backwards);
    void replaceOne();
    void replaceAll();
    void updateTitleAndButtons();

    QString m_path;
    QString m_displayPath;
    QString m_reservedBy;
    core::TextFile m_file;   ///< how the file is written on disk, as last read or saved
    QByteArray m_diskBytes;  ///< the bytes last read or written, to tell our own saves from others' changes
    bool m_readOnly = false;
    bool m_savedAny = false;

    CodeEditor *m_editor;
    NoticeBar *m_notice;
    QWidget *m_findBar;
    QLineEdit *m_find;
    QLineEdit *m_replace;
    QWidget *m_replaceRow;
    QLabel *m_findStatus;
    QPushButton *m_save;
    QPushButton *m_external;
    QFileSystemWatcher *m_watcher;
};

/// Opens `path` (repo-relative) of `backend`'s project in the built-in editor, read-only when someone
/// else reserved it, and refreshes the project's status when it was saved.
void openInTextEditor(QWidget *parent, core::IGitBackend &backend, const QString &path);

} // namespace gitease::ui
