#pragma once

#include <QHash>
#include <QObject>
#include <QStringList>

#include <functional>

class QCompleter;
class QLineEdit;
class QStandardItemModel;

namespace gitease::ui {

/// Offers project files after "#" in a note box, like channels in a chat app: the files changed
/// here first, then the rest, filtered by name as you type (owner feedback 2026-10-01, NT-2). A
/// picked file shows as "#name" in the box; storedText() turns those into `#{path}` references
/// and leaves any "#word" that was never picked as plain words.
class FileRefCompleter final : public QObject {
    Q_OBJECT
public:
    explicit FileRefCompleter(QLineEdit *box);

    /// Where the files come from, asked each time "#" is typed: the files to list first, then all.
    void setSource(std::function<QStringList()> firstFiles, std::function<QStringList()> allFiles);

    /// The box's text as it is stored, with picked files as references (core::fileRef).
    QString storedText() const;
    /// Puts a stored note in the box as it reads ("#name"), remembering its references.
    void setStoredText(const QString &stored);
    /// Forgets the files picked so far, after the note was saved or emptied.
    void clear();

private:
    /// Offers files for the word after the "#" just before the cursor, or hides the offer.
    void offer();
    /// Replaces the "#partial" before the cursor with "#name " for the picked path.
    void insert(const QString &path);

    QLineEdit *m_box;
    QCompleter *m_completer;
    QStandardItemModel *m_files;
    std::function<QStringList()> m_firstFiles;
    std::function<QStringList()> m_allFiles;
    QHash<QString, QString> m_picked; ///< "#name" shown in the box → the file's path
    class ChipLayer;
    ChipLayer *m_chips;               ///< draws each picked "#name" in the box as a chip
};

} // namespace gitease::ui
