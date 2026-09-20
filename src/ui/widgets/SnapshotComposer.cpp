#include "ui/widgets/SnapshotComposer.h"
#include "core/i18n/Localization.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace gitease::ui {

SnapshotComposer::SnapshotComposer(QWidget *parent)
    : QWidget(parent)
    , m_counts(new QLabel(this))
    , m_message(new QPlainTextEdit(this))
    , m_save(new QPushButton(core::L(QStringLiteral("composer.saveSnapshot")), this))
    , m_putAside(new QPushButton(core::L(QStringLiteral("composer.putAside")), this))
{
    m_message->setPlaceholderText(core::L(QStringLiteral("composer.describeWhatChangedRequired")));
    m_message->setTabChangesFocus(true);
    m_message->setMaximumHeight(m_message->fontMetrics().lineSpacing() * 5);
    m_message->installEventFilter(this);

    m_save->setDefault(true);
    // Ctrl+Enter on Windows/Linux, Cmd+Return on macOS (Qt maps Ctrl to Cmd there).
    m_save->setToolTip(core::L(QStringLiteral("composer.saveTickedFilesSnapshotShortcut"), {{QStringLiteral("shortcut"), QKeySequence(Qt::CTRL | Qt::Key_Return).toString(QKeySequence::NativeText)}}));

    connect(m_message, &QPlainTextEdit::textChanged, this, &SnapshotComposer::updateButton);
    m_putAside->setToolTip(core::L(QStringLiteral("composer.moveAllChangesOutWayNow")));
    connect(m_putAside, &QPushButton::clicked, this, &SnapshotComposer::putAsideRequested);
    connect(m_save, &QPushButton::clicked, this, [this] {
        if (m_save->isEnabled())
            emit saveRequested(message());
    });

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_counts);
    layout->addWidget(m_message);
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
        m_counts->setText(total == 1 ? core::L(QStringLiteral("composer.fileSaved")) : core::L(QStringLiteral("composer.allCountFilesSaved"), {{QStringLiteral("count"), total}}));
    else
        m_counts->setText(core::L(QStringLiteral("composer.countCountFilesSaved"), {{QStringLiteral("count"), chosen}, {QStringLiteral("count2"), total}}));
    updateButton();
}

void SnapshotComposer::setSaving(bool saving)
{
    m_saving = saving;
    m_save->setText(saving ? core::L(QStringLiteral("composer.savingMore")) : core::L(QStringLiteral("composer.saveSnapshot")));
    updateButton();
}

void SnapshotComposer::clearMessage()
{
    m_message->clear();
}

QString SnapshotComposer::message() const
{
    return m_message->toPlainText().trimmed();
}

bool SnapshotComposer::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_message && event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
        if (enter && key->modifiers().testFlag(Qt::ControlModifier)) {
            m_save->click();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void SnapshotComposer::updateButton()
{
    m_save->setEnabled(!m_saving && m_chosen > 0 && !message().isEmpty());
    m_putAside->setEnabled(!m_saving && m_total > 0);
}

} // namespace gitease::ui
