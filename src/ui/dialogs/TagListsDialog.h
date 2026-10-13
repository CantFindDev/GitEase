#pragma once

#include "core/model/SnapshotTags.h"

#include <QDialog>

class QVBoxLayout;

namespace gitease::ui {

/// Edits the conventions (the word a title starts with, like "fix") or the tags (labels like
/// "In review"), one list at a time, with a name and a colour each: rename in place, recolour from the palette or a colour
/// of one's own, remove, add. For one project, saved in its .gitease/config.json, or for every
/// project, saved in GitEase's settings.
class TagListsDialog final : public QDialog {
    Q_OBJECT
public:
    /// Whose lists these are; changes the heading and the explanation.
    enum class Scope { Project, Central };
    /// Which of the two lists is edited; the other is handed back as it came.
    enum class List { Conventions, Tags };

    TagListsDialog(Scope scope, List list, const QList<core::SnapshotTag> &conventions, const QList<core::TagDefinition> &tags,
                   QWidget *parent = nullptr);

    /// The conventions as edited, words made safe for titles, empty ones and repeats left out.
    QList<core::SnapshotTag> conventions() const;
    /// The tags as edited, empty names and repeats left out.
    QList<core::TagDefinition> tags() const;

private:
    /// One row being edited: what it was (id), what it is called and its colour.
    struct Entry {
        QString id;
        QString name;
        QString color;
        QString colorToken; ///< a default convention's own colour, used while `color` is empty
    };

    /// Shows `entries` in `into`, each with a colour chip, a name field and a remove button.
    void refill(QVBoxLayout *into, QList<Entry> &entries, bool words);

    QList<Entry> m_conventions;
    QList<Entry> m_tags;
    QVBoxLayout *m_conventionRows;
    QVBoxLayout *m_tagRows;
};

} // namespace gitease::ui
