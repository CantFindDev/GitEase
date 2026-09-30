#include "ui/components/MentionCompleter.h"

#include <QAbstractItemView>
#include <QCompleter>
#include <QLineEdit>
#include <QStringListModel>

#include <algorithm>

namespace gitease::ui {
namespace {

/// Where the "@" of the tag the cursor is in starts, or -1 when the cursor is not in one.
qsizetype tagStart(const QString &text, qsizetype cursor)
{
    const qsizetype at = text.lastIndexOf(QLatin1Char('@'), cursor - 1);
    if (at < 0 || (at > 0 && text.at(at - 1).isLetterOrNumber()))
        return -1;
    const QStringView typed = QStringView(text).mid(at + 1, cursor - at - 1);
    const qsizetype spaces = std::count(typed.begin(), typed.end(), QLatin1Char(' '));
    return spaces > 2 || typed.contains(QLatin1Char('\n')) ? -1 : at;
}

} // namespace

MentionCompleter::MentionCompleter(QLineEdit *box)
    : QObject(box)
    , m_box(box)
    , m_completer(new QCompleter(this))
    , m_names(new QStringListModel(this))
{
    m_completer->setModel(m_names);
    m_completer->setCaseSensitivity(Qt::CaseInsensitive);
    m_completer->setFilterMode(Qt::MatchStartsWith);
    m_completer->setCompletionMode(QCompleter::PopupCompletion);
    m_completer->setWidget(m_box);
    connect(m_completer, qOverload<const QString &>(&QCompleter::activated), this, &MentionCompleter::insert);
    connect(m_box, &QLineEdit::textEdited, this, &MentionCompleter::offer);
    setPeople({});
}

void MentionCompleter::setPeople(const QList<core::NotePerson> &people)
{
    m_people = people;
    QStringList names{QString(core::kEveryoneMention)};
    for (const core::NotePerson &person : people) {
        if (!person.name.isEmpty() && !names.contains(person.name))
            names.append(person.name);
    }
    m_names->setStringList(names);
}

QStringList MentionCompleter::mentions() const
{
    return core::mentionsIn(m_box->text(), m_people);
}

void MentionCompleter::offer()
{
    const QString text = m_box->text();
    const qsizetype at = tagStart(text, m_box->cursorPosition());
    if (at < 0) {
        m_completer->popup()->hide();
        return;
    }
    m_completer->setCompletionPrefix(text.mid(at + 1, m_box->cursorPosition() - at - 1));
    if (m_completer->completionCount() == 0) {
        m_completer->popup()->hide();
        return;
    }
    m_completer->complete();
}

void MentionCompleter::insert(const QString &name)
{
    const QString text = m_box->text();
    const qsizetype cursor = m_box->cursorPosition();
    const qsizetype at = tagStart(text, cursor);
    if (at < 0)
        return;
    const QString replaced = text.left(at + 1) + name + QLatin1Char(' ') + text.mid(cursor);
    m_box->setText(replaced);
    m_box->setCursorPosition(int(at + 1 + name.size() + 1));
}

} // namespace gitease::ui
