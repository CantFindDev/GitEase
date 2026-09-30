#pragma once

#include "core/notes/Notes.h"

#include <QObject>

class QCompleter;
class QLineEdit;
class QStringListModel;

namespace gitease::ui {

/// Suggests people after "@" in a note box: typing "@a" offers everyone whose name starts with "a",
/// and "@everyone"; picking one puts the whole name in place (docs/06). The box keeps plain text;
/// mentionsIn() reads the tags back out of it when the note is saved.
class MentionCompleter final : public QObject {
    Q_OBJECT
public:
    explicit MentionCompleter(QLineEdit *box);

    /// The people who can be tagged, usually everyone who has saved a snapshot in the project.
    void setPeople(const QList<core::NotePerson> &people);
    const QList<core::NotePerson> &people() const { return m_people; }

    /// The userIds (or kEveryoneMention) the box's text tags right now.
    QStringList mentions() const;

private:
    /// Offers names for the word after the "@" just before the cursor, or hides the offer.
    void offer();
    /// Replaces the "@partial" before the cursor with the picked name and a space.
    void insert(const QString &name);

    QLineEdit *m_box;
    QCompleter *m_completer;
    QStringListModel *m_names;
    QList<core::NotePerson> m_people;
};

} // namespace gitease::ui
