#pragma once

#include <QKeySequence>
#include <QList>
#include <QString>

#include <functional>

class QShortcut;
class QWidget;

namespace gitease::ui::Shortcuts {

/// Where a shortcut works: the whole project, or while one part of it has the keyboard.
enum class Scope { Project, ChangedFiles, PutAside, Inspector, Graph, Editor };

/// One shortcut: its id, its keys, where it works, and the wording key of what it does.
/// Single-letter keys (lazygit's way) never fire while a text field has the keyboard.
struct Entry {
    QString id;
    QKeySequence key;
    Scope scope = Scope::Project;
    QString keyWording; ///< shown instead of `key` when the keys are a group ("↑ ↓ ← →")
};

/// Every shortcut GitEase has, in the order the Keyboard shortcuts window lists them.
const QList<Entry> &all();

/// The keys of shortcut `id`; empty for an unknown id.
QKeySequence key(const QString &id);

/// The keys of shortcut `id` as a person reads them ("Ctrl+1", "P").
QString keyText(const QString &id);

/// What shortcut `id` does, in plain words.
QString description(const QString &id);

/// `tip` with the keys of shortcut `id` after it, so hovering a control teaches its shortcut.
QString tip(const QString &tip, const QString &id);

/// A shortcut on `parent` for `id`, active in `context`, that runs `action`.
QShortcut *add(QWidget *parent, const QString &id, Qt::ShortcutContext context, std::function<void()> action);

/// The heading of a scope in the Keyboard shortcuts window.
QString scopeName(Scope scope);

} // namespace gitease::ui::Shortcuts
