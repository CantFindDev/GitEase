#pragma once

#include "core/merge/MergeDocument.h"

#include <QDialog>

class QCheckBox;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;

namespace gitease::core {
class IGitBackend;
}

namespace gitease::ui {

class Switch;

// Combining a file two sides changed, line by line (like Fork or GitKraken): for each part both sides
// changed, tick the lines to keep from yours and theirs; the result underneath shows the file exactly as
// it will be saved. Parts only one side changed are already combined.
class MergeEditorDialog final : public QDialog {
    Q_OBJECT
public:
    MergeEditorDialog(core::IGitBackend &backend, const QString &path, const QString &yoursLabel,
                      const QString &theirsLabel, QWidget *parent = nullptr);

signals:
    // The file can't be combined line by line (e.g. an image); the caller offers whole-file choices.
    void notText();

private:
    void load();
    void showPart(int partNumber);
    void onLineToggled();
    void askOrder(int chunkIndex);
    void setWholeSide(bool yours);
    void refreshResult();
    void updateButtons();
    void save();

    core::IGitBackend &m_backend;
    QString m_path;
    QString m_yoursLabel;
    QString m_theirsLabel;

    core::MergeDocument m_document;
    QList<core::ChunkChoice> m_choices;
    QList<int> m_conflicts;     // chunk index of each part
    QList<bool> m_orderAsked;   // per chunk
    int m_part = 0;             // 0-based index into m_conflicts
    bool m_filling = false;

    QStackedWidget *m_pages;
    QLabel *m_loading;
    QLabel *m_partTitle;
    QLabel *m_before;
    QListWidget *m_yours;
    QListWidget *m_theirs;
    Switch *m_keepNothing;
    QLabel *m_order;
    QPushButton *m_changeOrder;
    QPushButton *m_previous;
    QPushButton *m_next;
    QPlainTextEdit *m_result;
    Switch *m_editByHand;
    QPushButton *m_save;
};

} // namespace gitease::ui
