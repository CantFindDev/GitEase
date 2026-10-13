#include "ui/shell/Shortcuts.h"

#include "core/i18n/Localization.h"

#include <QShortcut>
#include <QWidget>

namespace gitease::ui::Shortcuts {

const QList<Entry> &all()
{
    using S = Scope;
    static const QList<Entry> entries{
        {QStringLiteral("sectionChanges"), QKeySequence(Qt::CTRL | Qt::Key_1), S::Project, {}},
        {QStringLiteral("sectionAllVersions"), QKeySequence(Qt::CTRL | Qt::Key_2), S::Project, {}},
        {QStringLiteral("sectionFileTree"), QKeySequence(Qt::CTRL | Qt::Key_3), S::Project, {}},
        {QStringLiteral("sectionReserved"), QKeySequence(Qt::CTRL | Qt::Key_4), S::Project, {}},
        {QStringLiteral("sectionHelp"), QKeySequence(Qt::CTRL | Qt::Key_5), S::Project, {}},
        {QStringLiteral("sectionConsole"), QKeySequence(Qt::CTRL | Qt::Key_6), S::Project, {}},
        {QStringLiteral("sectionNotes"), QKeySequence(Qt::CTRL | Qt::Key_7), S::Project, {}},
        {QStringLiteral("sectionActivity"), QKeySequence(Qt::CTRL | Qt::Key_8), S::Project, {}},
        {QStringLiteral("nextRegion"), QKeySequence(Qt::Key_F6), S::Project, {}},
        {QStringLiteral("previousRegion"), QKeySequence(Qt::SHIFT | Qt::Key_F6), S::Project, {}},
        {QStringLiteral("search"), QKeySequence(Qt::Key_Slash), S::Project, {}},
        {QStringLiteral("sync"), QKeySequence(Qt::Key_P), S::Project, {}},
        {QStringLiteral("checkOnline"), QKeySequence(Qt::Key_F), S::Project, {}},
        {QStringLiteral("toggleRail"), QKeySequence(Qt::CTRL | Qt::Key_B), S::Project, {}},
        {QStringLiteral("toggleViewer"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_B), S::Project, {}},
        {QStringLiteral("pickVersion"), QKeySequence(Qt::Key_V), S::Project, {}},
        {QStringLiteral("newVersion"), QKeySequence(Qt::Key_N), S::Project, {}},
        {QStringLiteral("undo"), QKeySequence(Qt::CTRL | Qt::Key_Z), S::Project, {}},
        {QStringLiteral("shortcuts"), QKeySequence(Qt::Key_Question), S::Project, {}},
        {QStringLiteral("tick"), QKeySequence(Qt::Key_Space), S::ChangedFiles, {}},
        {QStringLiteral("tickAll"), QKeySequence(Qt::Key_A), S::ChangedFiles, {}},
        {QStringLiteral("writeTitle"), QKeySequence(Qt::Key_C), S::ChangedFiles, {}},
        {QStringLiteral("save"), QKeySequence(Qt::CTRL | Qt::Key_Return), S::ChangedFiles, {}},
        {QStringLiteral("discard"), QKeySequence(Qt::Key_D), S::ChangedFiles, {}},
        {QStringLiteral("putAside"), QKeySequence(Qt::Key_S), S::ChangedFiles, {}},
        {QStringLiteral("openFile"), QKeySequence(Qt::Key_O), S::ChangedFiles, {}},
        {QStringLiteral("keptTick"), QKeySequence(Qt::Key_Space), S::PutAside, {}},
        {QStringLiteral("bringBack"), QKeySequence(Qt::Key_B), S::PutAside, {}},
        {QStringLiteral("zoomFit"), QKeySequence(Qt::CTRL | Qt::Key_0), S::Inspector, {}},
        {QStringLiteral("zoomLifeSize"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_0), S::Inspector, {}},
        {QStringLiteral("zoomIn"), QKeySequence(Qt::CTRL | Qt::Key_Equal), S::Inspector, {}},
        {QStringLiteral("zoomOut"), QKeySequence(Qt::CTRL | Qt::Key_Minus), S::Inspector, {}},
        {QStringLiteral("graphMove"), QKeySequence(), S::Graph, QStringLiteral("shortcuts.keys.arrows")},
        {QStringLiteral("graphZoomIn"), QKeySequence(Qt::Key_Plus), S::Graph, {}},
        {QStringLiteral("graphZoomOut"), QKeySequence(Qt::Key_Minus), S::Graph, {}},
        {QStringLiteral("graphFit"), QKeySequence(Qt::Key_Home), S::Graph, {}},
        {QStringLiteral("graphSkip"), QKeySequence(Qt::Key_Escape), S::Graph, {}},
        {QStringLiteral("editorSave"), QKeySequence(Qt::CTRL | Qt::Key_S), S::Editor, {}},
        {QStringLiteral("editorFind"), QKeySequence(Qt::CTRL | Qt::Key_F), S::Editor, {}},
        {QStringLiteral("editorReplace"), QKeySequence(Qt::CTRL | Qt::Key_H), S::Editor, {}},
        {QStringLiteral("editorFindNext"), QKeySequence(Qt::Key_F3), S::Editor, {}},
        {QStringLiteral("editorFindPrevious"), QKeySequence(Qt::SHIFT | Qt::Key_F3), S::Editor, {}},
    };
    return entries;
}

namespace {

/// The entry for `id`, or null.
const Entry *find(const QString &id)
{
    for (const Entry &entry : all()) {
        if (entry.id == id)
            return &entry;
    }
    return nullptr;
}

} // namespace

QKeySequence key(const QString &id)
{
    const Entry *entry = find(id);
    return entry ? entry->key : QKeySequence();
}

QString keyText(const QString &id)
{
    const Entry *entry = find(id);
    if (!entry)
        return {};
    if (!entry->keyWording.isEmpty())
        return core::L(entry->keyWording);
    if (entry->key == QKeySequence(Qt::Key_Space))
        return core::L(QStringLiteral("shortcuts.keys.space"));
    return entry->key.toString(QKeySequence::NativeText);
}

QString description(const QString &id)
{
    return core::L(QStringLiteral("shortcuts.does.%1").arg(id));
}

QString tip(const QString &tip, const QString &id)
{
    const QString keys = keyText(id);
    if (keys.isEmpty())
        return tip;
    return core::L(QStringLiteral("shortcuts.tip"), {{QStringLiteral("tip"), tip}, {QStringLiteral("keys"), keys}});
}

QShortcut *add(QWidget *parent, const QString &id, Qt::ShortcutContext context, std::function<void()> action)
{
    auto *shortcut = new QShortcut(key(id), parent);
    shortcut->setContext(context);
    QObject::connect(shortcut, &QShortcut::activated, parent, std::move(action));
    return shortcut;
}

QString scopeName(Scope scope)
{
    switch (scope) {
    case Scope::Project:
        return core::L(QStringLiteral("shortcuts.scope.project"));
    case Scope::ChangedFiles:
        return core::L(QStringLiteral("shortcuts.scope.changedFiles"));
    case Scope::PutAside:
        return core::L(QStringLiteral("shortcuts.scope.putAside"));
    case Scope::Inspector:
        return core::L(QStringLiteral("shortcuts.scope.inspector"));
    case Scope::Graph:
        return core::L(QStringLiteral("shortcuts.scope.graph"));
    case Scope::Editor:
        return core::L(QStringLiteral("shortcuts.scope.editor"));
    }
    return {};
}

} // namespace gitease::ui::Shortcuts
