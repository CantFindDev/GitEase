#include "ui/components/FileRefCompleter.h"

#include "core/notes/NoteRefs.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QAbstractItemView>
#include <QCompleter>
#include <QLineEdit>
#include <QSet>
#include <QEvent>
#include <QPainter>
#include <QStandardItemModel>

#include <algorithm>

namespace gitease::ui {
namespace {

constexpr int kPathRole = Qt::UserRole + 1;

/// Where the "#" of the reference the cursor is in starts, or -1 when the cursor is not in one.
qsizetype refStart(const QString &text, qsizetype cursor)
{
    const qsizetype at = text.lastIndexOf(QLatin1Char('#'), cursor - 1);
    if (at < 0 || (at > 0 && text.at(at - 1).isLetterOrNumber()))
        return -1;
    const QStringView typed = QStringView(text).mid(at + 1, cursor - at - 1);
    const qsizetype spaces = std::count(typed.begin(), typed.end(), QLatin1Char(' '));
    return spaces > 2 || typed.startsWith(QLatin1Char('{')) ? -1 : at;
}

} // namespace

/// Lies over the note box and outlines every picked "#name" in it as a chip. The box keeps plain
/// text; where each word is comes from the box's own cursor position, so scrolled text still lines up.
class FileRefCompleter::ChipLayer final : public QWidget {
public:
    ChipLayer(QLineEdit *box, const QHash<QString, QString> &picked)
        : QWidget(box)
        , m_box(box)
        , m_picked(picked)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
        box->installEventFilter(this);
        connect(box, &QLineEdit::textChanged, this, QOverload<>::of(&QWidget::update));
        connect(box, &QLineEdit::cursorPositionChanged, this, QOverload<>::of(&QWidget::update));
        setGeometry(box->rect());
        show();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_box && event->type() == QEvent::Resize)
            setGeometry(m_box->rect());
        return QWidget::eventFilter(watched, event);
    }

    void paintEvent(QPaintEvent *) override
    {
        if (m_picked.isEmpty())
            return;
        const QString text = m_box->text();
        const QFontMetricsF metrics(m_box->font());
        const QRectF cursor = m_box->inputMethodQuery(Qt::ImCursorRectangle).toRectF();
        const qreal cursorX = cursor.left() - metrics.horizontalAdvance(text.left(m_box->cursorPosition()));
        const qreal pad = themeSpace(QStringLiteral("xs")) / 2.0;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setClipRect(contentsRect());
        QColor fill = themeColor(QStringLiteral("color.accent.text"));
        fill.setAlphaF(float(Theme::instance().alpha(QStringLiteral("alpha.noticeFill"), 0.18)));
        for (auto it = m_picked.cbegin(); it != m_picked.cend(); ++it) {
            for (qsizetype at = text.indexOf(it.key()); at >= 0; at = text.indexOf(it.key(), at + it.key().size())) {
                const qreal left = cursorX + metrics.horizontalAdvance(text.left(at)) - pad;
                const qreal right = cursorX + metrics.horizontalAdvance(text.left(at + it.key().size())) + pad;
                const QRectF chip(left, cursor.top(), right - left, cursor.height());
                painter.setPen(QPen(themeColor(QStringLiteral("color.accent.text")), 1));
                painter.setBrush(fill);
                painter.drawRoundedRect(chip, themeRadius(QStringLiteral("sm")), themeRadius(QStringLiteral("sm")));
            }
        }
    }

private:
    QLineEdit *m_box;
    const QHash<QString, QString> &m_picked;
};

FileRefCompleter::FileRefCompleter(QLineEdit *box)
    : QObject(box)
    , m_box(box)
    , m_completer(new QCompleter(this))
    , m_files(new QStandardItemModel(this))
    , m_chips(new ChipLayer(box, m_picked))
{
    m_completer->setModel(m_files);
    m_completer->setCompletionRole(Qt::EditRole);
    m_completer->setCaseSensitivity(Qt::CaseInsensitive);
    m_completer->setFilterMode(Qt::MatchContains);
    m_completer->setCompletionMode(QCompleter::PopupCompletion);
    m_completer->setMaxVisibleItems(10);
    m_completer->setWidget(m_box);
    connect(m_completer, qOverload<const QModelIndex &>(&QCompleter::activated), this, [this](const QModelIndex &index) {
        insert(index.data(kPathRole).toString());
    });
    connect(m_box, &QLineEdit::textEdited, this, &FileRefCompleter::offer);
}

void FileRefCompleter::setSource(std::function<QStringList()> firstFiles, std::function<QStringList()> allFiles)
{
    m_firstFiles = std::move(firstFiles);
    m_allFiles = std::move(allFiles);
}

void FileRefCompleter::offer()
{
    const QString text = m_box->text();
    const qsizetype at = refStart(text, m_box->cursorPosition());
    if (at < 0 || (!m_firstFiles && !m_allFiles)) {
        m_completer->popup()->hide();
        return;
    }
    if (m_files->rowCount() == 0 || m_box->property("gitease.refAt").toLongLong() != at) {
        m_box->setProperty("gitease.refAt", at);
        m_files->clear();
        QSet<QString> listed;
        QStringList paths = m_firstFiles ? m_firstFiles() : QStringList();
        if (m_allFiles)
            paths += m_allFiles();
        for (const QString &path : std::as_const(paths)) {
            if (path.isEmpty() || listed.contains(path))
                continue;
            listed.insert(path);
            const QString name = path.section(QLatin1Char('/'), -1);
            const QString folder = path.section(QLatin1Char('/'), 0, -2);
            auto *item = new QStandardItem(Icons::instance().icon(QStringLiteral("file")),
                                           folder.isEmpty() ? name : name + QStringLiteral("   ") + folder);
            item->setData(name, Qt::EditRole);
            item->setData(folder.isEmpty() ? name : name + QStringLiteral("   ") + folder, Qt::DisplayRole);
            item->setData(path, kPathRole);
            m_files->appendRow(item);
        }
    }
    m_completer->setCompletionPrefix(text.mid(at + 1, m_box->cursorPosition() - at - 1));
    if (m_completer->completionCount() == 0) {
        m_completer->popup()->hide();
        return;
    }
    m_completer->complete();
}

void FileRefCompleter::insert(const QString &path)
{
    const QString text = m_box->text();
    const qsizetype cursor = m_box->cursorPosition();
    const qsizetype at = refStart(text, cursor);
    if (at < 0 || path.isEmpty())
        return;
    const QString shown = QLatin1Char('#') + path.section(QLatin1Char('/'), -1);
    m_picked.insert(shown, path);
    m_chips->update();
    m_box->setText(text.left(at) + shown + QLatin1Char(' ') + text.mid(cursor));
    m_box->setCursorPosition(int(at + shown.size() + 1));
    m_box->setProperty("gitease.refAt", -1);
}

void FileRefCompleter::clear()
{
    m_picked.clear();
    m_chips->update();
}

void FileRefCompleter::setStoredText(const QString &stored)
{
    m_picked.clear();
    for (const QString &path : core::filesInNote(stored))
        m_picked.insert(QLatin1Char('#') + path.section(QLatin1Char('/'), -1), path);
    m_box->setText(core::readableNoteText(stored));
    m_chips->update();
}

QString FileRefCompleter::storedText() const
{
    const QString text = m_box->text().trimmed();
    struct Found {
        qsizetype at;
        qsizetype length;
        QString path;
    };
    QList<Found> found;
    for (auto it = m_picked.cbegin(); it != m_picked.cend(); ++it) {
        for (qsizetype at = text.indexOf(it.key()); at >= 0; at = text.indexOf(it.key(), at + it.key().size()))
            found.append({at, it.key().size(), it.value()});
    }
    std::sort(found.begin(), found.end(), [](const Found &a, const Found &b) {
        return a.at != b.at ? a.at < b.at : a.length > b.length;
    });
    QString stored;
    qsizetype done = 0;
    for (const Found &ref : std::as_const(found)) {
        if (ref.at < done)
            continue;
        stored += core::escapeNoteWords(text.mid(done, ref.at - done)) + core::fileRef(ref.path);
        done = ref.at + ref.length;
    }
    stored += core::escapeNoteWords(text.mid(done));
    return stored;
}

} // namespace gitease::ui
