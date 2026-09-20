#include "ui/widgets/SnapshotComposer.h"

#include "core/i18n/Localization.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace gitease::ui {

SnapshotComposer::SnapshotComposer(QWidget *parent)
    : QWidget(parent)
    , m_counts(new QLabel(this))
    , m_title(new QLineEdit(this))
    , m_description(new QPlainTextEdit(this))
    , m_save(new QPushButton(core::L(QStringLiteral("composer.saveSnapshot")), this))
    , m_putAside(new QPushButton(core::L(QStringLiteral("composer.putAside")), this))
{
    m_title->setPlaceholderText(core::L(QStringLiteral("composer.titlePlaceholder")));
    m_title->installEventFilter(this);

    m_description->setPlaceholderText(core::L(QStringLiteral("composer.descriptionPlaceholder")));
    m_description->setTabChangesFocus(true);
    m_description->setMaximumHeight(m_description->fontMetrics().lineSpacing() * 4);
    m_description->installEventFilter(this);

    m_save->setDefault(true);
    // Ctrl+Enter on Windows/Linux, Cmd+Return on macOS (Qt maps Ctrl to Cmd there).
    m_save->setToolTip(core::L(QStringLiteral("composer.saveTickedFilesSnapshotShortcut"),
                               {{QStringLiteral("shortcut"),
                                 QKeySequence(Qt::CTRL | Qt::Key_Return).toString(QKeySequence::NativeText)}}));

    connect(m_title, &QLineEdit::textChanged, this, &SnapshotComposer::updateButton);
    connect(m_description, &QPlainTextEdit::textChanged, this, &SnapshotComposer::updateButton);
    m_putAside->setToolTip(core::L(QStringLiteral("composer.moveAllChangesOutWayNow")));
    connect(m_putAside, &QPushButton::clicked, this, &SnapshotComposer::putAsideRequested);
    connect(m_save, &QPushButton::clicked, this, [this] {
        if (m_save->isEnabled())
            emit saveRequested(message());
    });

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_counts);
    layout->addWidget(m_title);
    layout->addWidget(m_description);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_putAside);
    buttons->addWidget(m_save, 1);
    layout->addLayout(buttons);

    setFileCounts(0, 0);
}

void SnapshotComposer::setFileCounts(int chosen, int total)
{
    m_chosen = chosen;
    m_total = total;
    if (total == 0)
        m_counts->clear();
    else if (chosen == total)
        m_counts->setText(total == 1 ? core::L(QStringLiteral("composer.fileSaved"))
                                     : core::L(QStringLiteral("composer.allCountFilesSaved"),
                                               {{QStringLiteral("count"), total}}));
    else
        m_counts->setText(core::L(QStringLiteral("composer.countCountFilesSaved"),
                                  {{QStringLiteral("count"), chosen}, {QStringLiteral("count2"), total}}));
    updateButton();
}

void SnapshotComposer::setSaving(bool saving)
{
    m_saving = saving;
    m_save->setText(saving ? core::L(QStringLiteral("composer.savingMore"))
                           : core::L(QStringLiteral("composer.saveSnapshot")));
    updateButton();
}

void SnapshotComposer::clearMessage()
{
    m_title->clear();
    m_description->clear();
}

QString SnapshotComposer::title() const
{
    return m_title->text().trimmed();
}

QString SnapshotComposer::description() const
{
    return m_description->toPlainText().trimmed();
}

QString SnapshotComposer::message() const
{
    const QString heading = title();
    if (heading.isEmpty())
        return {};
    const QString rest = description();
    // A blank line between them is how Git itself tells a subject from a body, which is what lets
    // History and the graph show the title on its own.
    return rest.isEmpty() ? heading : heading + QStringLiteral("\n\n") + rest;
}

bool SnapshotComposer::eventFilter(QObject *watched, QEvent *event)
{
    if ((watched == m_title || watched == m_description) && event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
        if (enter && key->modifiers().testFlag(Qt::ControlModifier)) {
            m_save->click();
            return true;
        }
        // Enter in the title moves on rather than saving: the description is right there, and
        // saving from a one-line box by accident is how half-written titles get committed.
        if (enter && watched == m_title && key->modifiers() == Qt::NoModifier) {
            m_description->setFocus();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void SnapshotComposer::updateButton()
{
    // The description is optional; only the title decides whether there is something to save.
    m_save->setEnabled(!m_saving && m_chosen > 0 && !title().isEmpty());
    m_putAside->setEnabled(!m_saving && m_total > 0);
}

} // namespace gitease::ui
