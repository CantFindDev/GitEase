#include "ui/dialogs/TextEditorDialog.h"

#include "core/fs/PathUtils.h"
#include "core/i18n/Localization.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/shell/Shortcuts.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/CodeEditor.h"
#include "ui/widgets/NoticeBar.h"

#include <QCloseEvent>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QTextBlock>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace gitease::ui {

TextEditorDialog::TextEditorDialog(const QString &absolutePath, const QString &displayPath, const QString &reservedBy,
                                   QWidget *parent)
    : QDialog(parent)
    , m_path(absolutePath)
    , m_displayPath(displayPath)
    , m_reservedBy(reservedBy)
    , m_editor(new CodeEditor(this))
    , m_notice(new NoticeBar(NoticeBar::Tone::Info, this))
    , m_findBar(new QWidget(this))
    , m_find(new QLineEdit(m_findBar))
    , m_replace(new QLineEdit(m_findBar))
    , m_replaceRow(new QWidget(m_findBar))
    , m_findStatus(new QLabel(m_findBar))
    , m_save(new QPushButton(core::L(QStringLiteral("editor.save")), this))
    , m_external(new QPushButton(core::L(QStringLiteral("editor.openExternal")), this))
    , m_watcher(new QFileSystemWatcher(this))
{
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    m_notice->hide();
    new SyntaxHighlighter(m_editor->document(), core::TextEditing::syntaxFor(absolutePath));

    m_find->setPlaceholderText(core::L(QStringLiteral("editor.findPlaceholder")));
    m_find->setClearButtonEnabled(true);
    m_replace->setPlaceholderText(core::L(QStringLiteral("editor.replacePlaceholder")));
    m_replace->setClearButtonEnabled(true);
    auto *previous = new QPushButton(core::L(QStringLiteral("editor.previous")), m_findBar);
    auto *next = new QPushButton(core::L(QStringLiteral("editor.next")), m_findBar);
    auto *replaceOne = new QPushButton(core::L(QStringLiteral("editor.replace")), m_replaceRow);
    auto *replaceAll = new QPushButton(core::L(QStringLiteral("editor.replaceAll")), m_replaceRow);
    previous->setToolTip(Shortcuts::tip(core::L(QStringLiteral("editor.previous")), QStringLiteral("editorFindPrevious")));
    next->setToolTip(Shortcuts::tip(core::L(QStringLiteral("editor.next")), QStringLiteral("editorFindNext")));
    m_findStatus->setForegroundRole(QPalette::PlaceholderText);
    connect(m_find, &QLineEdit::returnPressed, this, [this] { findNext(false); });
    connect(m_find, &QLineEdit::textChanged, this, &TextEditorDialog::findAsTyped);
    connect(previous, &QPushButton::clicked, this, [this] { findNext(true); });
    connect(next, &QPushButton::clicked, this, [this] { findNext(false); });
    connect(replaceOne, &QPushButton::clicked, this, &TextEditorDialog::replaceOne);
    connect(replaceAll, &QPushButton::clicked, this, &TextEditorDialog::replaceAll);
    auto *findRow = new QHBoxLayout;
    findRow->setContentsMargins(0, 0, 0, 0);
    findRow->addWidget(m_find, 1);
    findRow->addWidget(previous);
    findRow->addWidget(next);
    findRow->addWidget(m_findStatus);
    auto *replaceLayout = new QHBoxLayout(m_replaceRow);
    replaceLayout->setContentsMargins(0, 0, 0, 0);
    replaceLayout->addWidget(m_replace, 1);
    replaceLayout->addWidget(replaceOne);
    replaceLayout->addWidget(replaceAll);
    auto *findLayout = new QVBoxLayout(m_findBar);
    findLayout->setContentsMargins(0, 0, 0, 0);
    findLayout->setSpacing(themeSpace(QStringLiteral("xs")));
    findLayout->addLayout(findRow);
    findLayout->addWidget(m_replaceRow);
    m_findBar->hide();

    m_save->setToolTip(Shortcuts::tip(core::L(QStringLiteral("editor.saveHint")), QStringLiteral("editorSave")));
    m_save->setDefault(false);
    m_save->setAutoDefault(false);
    m_external->setAutoDefault(false);
    m_external->setToolTip(core::L(QStringLiteral("editor.openExternalHint")));
    connect(m_save, &QPushButton::clicked, this, [this] { save(); });
    connect(m_external, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(m_path)); });
    auto *buttons = new QDialogButtonBox(this);
    buttons->addButton(m_external, QDialogButtonBox::ActionRole);
    buttons->addButton(m_save, QDialogButtonBox::AcceptRole);
    QPushButton *close = buttons->addButton(QDialogButtonBox::Close);
    close->setText(core::L(QStringLiteral("editor.close")));
    close->setAutoDefault(false);
    connect(close, &QPushButton::clicked, this, &TextEditorDialog::reject);

    Shortcuts::add(this, QStringLiteral("editorSave"), Qt::WindowShortcut, [this] { save(); });
    Shortcuts::add(this, QStringLiteral("editorFind"), Qt::WindowShortcut, [this] { showFind(false); });
    Shortcuts::add(this, QStringLiteral("editorReplace"), Qt::WindowShortcut, [this] { showFind(true); });
    Shortcuts::add(this, QStringLiteral("editorFindNext"), Qt::WindowShortcut, [this] { findNext(false); });
    Shortcuts::add(this, QStringLiteral("editorFindPrevious"), Qt::WindowShortcut, [this] { findNext(true); });

    connect(m_editor->document(), &QTextDocument::modificationChanged, this, &TextEditorDialog::updateTitleAndButtons);
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, [this] {
        QTimer::singleShot(150, this, &TextEditorDialog::onChangedOnDisk);
    });

    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addWidget(m_notice);
    layout->addWidget(m_findBar);
    layout->addWidget(m_editor, 1);
    layout->addWidget(buttons);
    resize(900, 640);

    load();
}

void TextEditorDialog::load()
{
    QFile file(m_path);
    const qint64 size = file.exists() ? file.size() : -1;
    QByteArray bytes;
    if (size >= 0 && size <= core::TextEditing::kMaxBytes && file.open(QIODevice::ReadOnly))
        bytes = file.readAll();
    core::EditBlock block = core::TextEditing::check(size, bytes, !m_reservedBy.isEmpty());
    std::optional<core::TextFile> text;
    if (block == core::EditBlock::None || block == core::EditBlock::ReservedByOther) {
        text = core::TextEditing::decode(bytes);
        if (!text)
            block = core::EditBlock::NotText;
    }

    m_diskBytes = bytes;
    m_readOnly = block != core::EditBlock::None;
    m_file = text.value_or(core::TextFile{});
    m_editor->setPlainText(block == core::EditBlock::LongLines ? QString() : m_file.text);
    m_editor->document()->setModified(false);
    m_editor->setReadOnly(m_readOnly);

    m_notice->clearButtons();
    switch (block) {
    case core::EditBlock::None:
        m_notice->hide();
        break;
    case core::EditBlock::TooBig:
        m_notice->setText(core::L(QStringLiteral("editor.tooBig"),
                                  {{QStringLiteral("size"), QLocale().formattedDataSize(size)},
                                   {QStringLiteral("limit"), QLocale().formattedDataSize(core::TextEditing::kMaxBytes)}}));
        m_notice->show();
        break;
    case core::EditBlock::NotText:
        m_notice->setText(core::L(QStringLiteral("editor.notText")));
        m_notice->show();
        break;
    case core::EditBlock::LongLines:
        m_notice->setText(core::L(QStringLiteral("editor.longLines")));
        m_notice->show();
        break;
    case core::EditBlock::ReservedByOther:
        m_notice->setText(core::L(QStringLiteral("editor.reserved"), {{QStringLiteral("person"), m_reservedBy}}));
        m_notice->show();
        break;
    case core::EditBlock::Missing:
        m_notice->setText(core::L(QStringLiteral("editor.missing")));
        m_notice->show();
        break;
    }
    if (!m_watcher->files().contains(m_path) && QFileInfo::exists(m_path))
        m_watcher->addPath(m_path);
    updateTitleAndButtons();
}

bool TextEditorDialog::save()
{
    if (m_readOnly || !m_editor->document()->isModified())
        return true;
    core::TextFile edited = m_file;
    edited.text = m_editor->toPlainText();
    const QByteArray bytes = core::TextEditing::encode(edited);
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        QMessageBox::warning(this, core::L(QStringLiteral("editor.saveFailedTitle")),
                             core::L(QStringLiteral("editor.saveFailed"), {{QStringLiteral("file"), m_displayPath},
                                                                            {QStringLiteral("reason"), file.errorString()}}));
        return false;
    }
    m_file = edited;
    m_diskBytes = bytes;
    m_savedAny = true;
    m_editor->document()->setModified(false);
    m_notice->hide();
    if (!m_watcher->files().contains(m_path))
        m_watcher->addPath(m_path);
    return true;
}

void TextEditorDialog::onChangedOnDisk()
{
    if (!m_watcher->files().contains(m_path) && QFileInfo::exists(m_path))
        m_watcher->addPath(m_path);
    QFile file(m_path);
    QByteArray bytes;
    if (file.open(QIODevice::ReadOnly))
        bytes = file.readAll();
    if (bytes == m_diskBytes && file.exists())
        return;
    if (!m_editor->document()->isModified()) {
        const int line = m_editor->textCursor().blockNumber();
        load();
        QTextCursor cursor(m_editor->document()->findBlockByNumber(std::min(line, m_editor->blockCount() - 1)));
        m_editor->setTextCursor(cursor);
        return;
    }
    m_notice->clearButtons();
    m_notice->setText(core::L(QStringLiteral("editor.changedOnDisk")));
    connect(m_notice->addButton(core::L(QStringLiteral("editor.loadFromDisk"))), &QPushButton::clicked, this, [this] { load(); });
    connect(m_notice->addButton(core::L(QStringLiteral("editor.keepMine"))), &QPushButton::clicked, this, [this, bytes] {
        m_diskBytes = bytes;
        m_notice->hide();
    });
    m_notice->show();
}

bool TextEditorDialog::mayClose()
{
    if (m_readOnly || !m_editor->document()->isModified())
        return true;
    QMessageBox box(QMessageBox::Question, core::L(QStringLiteral("editor.unsavedTitle")),
                    core::L(QStringLiteral("editor.unsaved"), {{QStringLiteral("file"), m_displayPath}}), QMessageBox::NoButton, this);
    QPushButton *saveIt = box.addButton(core::L(QStringLiteral("editor.save")), QMessageBox::AcceptRole);
    QPushButton *drop = box.addButton(core::L(QStringLiteral("editor.dontSave")), QMessageBox::DestructiveRole);
    QPushButton *stay = box.addButton(core::L(QStringLiteral("editor.keepEditing")), QMessageBox::RejectRole);
    box.setDefaultButton(saveIt);
    box.setEscapeButton(stay);
    box.exec();
    if (box.clickedButton() == saveIt)
        return save();
    return box.clickedButton() == drop;
}

void TextEditorDialog::reject()
{
    if (m_findBar->isVisible() && (m_find->hasFocus() || m_replace->hasFocus())) {
        m_findBar->hide();
        m_editor->setFindText({});
        m_editor->setFocus();
        return;
    }
    if (mayClose())
        QDialog::reject();
}

void TextEditorDialog::closeEvent(QCloseEvent *event)
{
    if (mayClose())
        event->accept();
    else
        event->ignore();
}

void TextEditorDialog::showFind(bool withReplace)
{
    m_findBar->show();
    m_replaceRow->setVisible(withReplace && !m_readOnly);
    const QString selected = m_editor->textCursor().selectedText();
    if (!selected.isEmpty() && !selected.contains(QChar::ParagraphSeparator))
        m_find->setText(selected);
    findAsTyped(m_find->text());
    m_find->setFocus();
    m_find->selectAll();
}

void TextEditorDialog::findAsTyped(const QString &wanted)
{
    const int matches = m_editor->setFindText(wanted);
    if (wanted.isEmpty()) {
        m_findStatus->clear();
        return;
    }
    if (matches == 0) {
        m_findStatus->setText(core::L(QStringLiteral("editor.notFound")));
        return;
    }
    m_findStatus->setText(core::Ln(QStringLiteral("editor.matches"), matches));
    QTextCursor from = m_editor->textCursor();
    from.setPosition(from.selectionStart());
    QTextCursor found = m_editor->document()->find(wanted, from);
    if (found.isNull())
        found = m_editor->document()->find(wanted, 0);
    m_editor->setTextCursor(found);
}

bool TextEditorDialog::findNext(bool backwards)
{
    const QString wanted = m_find->text();
    if (wanted.isEmpty()) {
        showFind(m_replaceRow->isVisible());
        return false;
    }
    const QTextDocument::FindFlags flags = backwards ? QTextDocument::FindBackward : QTextDocument::FindFlags();
    QTextCursor found = m_editor->document()->find(wanted, m_editor->textCursor(), flags);
    if (found.isNull()) {
        QTextCursor wrap(m_editor->document());
        if (backwards)
            wrap.movePosition(QTextCursor::End);
        found = m_editor->document()->find(wanted, wrap, flags);
    }
    if (found.isNull()) {
        m_findStatus->setText(core::L(QStringLiteral("editor.notFound")));
        return false;
    }
    m_findStatus->setText(core::Ln(QStringLiteral("editor.matches"), m_editor->setFindText(wanted)));
    m_editor->setTextCursor(found);
    return true;
}

void TextEditorDialog::replaceOne()
{
    if (m_readOnly)
        return;
    QTextCursor cursor = m_editor->textCursor();
    if (cursor.hasSelection() && cursor.selectedText().compare(m_find->text(), Qt::CaseInsensitive) == 0)
        cursor.insertText(m_replace->text());
    findNext(false);
}

void TextEditorDialog::replaceAll()
{
    const QString wanted = m_find->text();
    if (m_readOnly || wanted.isEmpty())
        return;
    QTextCursor cursor(m_editor->document());
    cursor.beginEditBlock();
    int count = 0;
    QTextCursor found = m_editor->document()->find(wanted, cursor);
    while (!found.isNull()) {
        found.insertText(m_replace->text());
        ++count;
        found = m_editor->document()->find(wanted, found);
    }
    cursor.endEditBlock();
    m_findStatus->setText(core::Ln(QStringLiteral("editor.replaced"), count));
}

void TextEditorDialog::updateTitleAndButtons()
{
    const bool modified = m_editor->document()->isModified();
    const QString name = QFileInfo(m_path).fileName();
    setWindowTitle(core::L(m_readOnly ? QStringLiteral("editor.titleReadOnly")
                                      : (modified ? QStringLiteral("editor.titleModified") : QStringLiteral("editor.title")),
                           {{QStringLiteral("file"), name}}));
    m_save->setEnabled(!m_readOnly && modified);
    m_save->setVisible(!m_readOnly);
}

void openInTextEditor(QWidget *parent, core::IGitBackend &backend, const QString &path)
{
    const core::RepositoryState &state = *backend.state();
    QString reservedBy;
    for (const core::FileLock &lock : state.locks()) {
        if (lock.path == path && !lock.mine)
            reservedBy = lock.owner;
    }
    TextEditorDialog editor(core::PathUtils::absolutePath(state.root(), path), core::PathUtils::displayPath(path), reservedBy, parent);
    editor.exec();
    if (editor.savedAny())
        backend.refreshStatus();
}

} // namespace gitease::ui
