#include "ui/widgets/VersionCardsWidget.h"

#include "ui/KeptWorkText.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>

#include <algorithm>

namespace gitease::ui {
namespace {

constexpr int kRowRole = Qt::UserRole + 1;
constexpr int kCardWidth = 310;

QString quoted(const QString &text)
{
    return QStringLiteral("\"%1\"").arg(text);
}

} // namespace

VersionCardsWidget::VersionCardsWidget(QWidget *parent)
    : QWidget(parent)
    , m_scroll(new QScrollArea(this))
    , m_strip(new QWidget(m_scroll))
    , m_layout(new QHBoxLayout(m_strip))
{
    m_layout->setContentsMargins(2, 2, 2, 2);
    m_layout->setSpacing(12);
    m_layout->addStretch();
    m_scroll->setWidget(m_strip);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_scroll);
}

void VersionCardsWidget::setCards(const core::Timeline &timeline, const QList<core::VersionCard> &cards,
                                  const QString &currentVersion, bool canBringIn)
{
    const int scroll = m_scroll->horizontalScrollBar()->value();
    m_lists.clear();
    while (QLayoutItem *item = m_layout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->hide();
            widget->deleteLater(); // a card's button may be the one that started this
        }
        delete item;
    }
    for (const core::VersionCard &card : cards)
        m_layout->addWidget(createCard(timeline, card, currentVersion, canBringIn));
    m_layout->addStretch();
    m_scroll->horizontalScrollBar()->setValue(scroll);
}

QWidget *VersionCardsWidget::createCard(const core::Timeline &timeline, const core::VersionCard &card,
                                        const QString &currentVersion, bool canBringIn)
{
    const QColor color = TimelineDelegate::laneColor(card.colorIndex);
    auto *frame = new QFrame(m_strip);
    frame->setObjectName(QStringLiteral("versionCard"));
    frame->setFixedWidth(kCardWidth);
    frame->setStyleSheet(QStringLiteral("#versionCard { border: %1px solid %2; border-top: 6px solid %3; border-radius: 10px; }")
                             .arg(card.isCurrent ? 2 : 1)
                             .arg(card.isCurrent ? color.name() : QStringLiteral("rgba(128,128,128,0.45)"), color.name()));

    // ---- Name and badge ----
    auto *name = new QLabel(QStringLiteral("<span style=\"color:%1\">●</span> <b>%2</b>").arg(color.name(), card.name.toHtmlEscaped()), frame);
    QFont nameFont = name->font();
    nameFont.setPointSizeF(nameFont.pointSizeF() * 1.2);
    name->setFont(nameFont);
    name->setTextFormat(Qt::RichText);
    auto *header = new QHBoxLayout;
    header->addWidget(name, 1);
    if (card.isCurrent || !card.exists) {
        auto *badge = new QLabel(card.isCurrent ? tr("You're working on this") : tr("Deleted"), frame);
        badge->setStyleSheet(QStringLiteral("QLabel { background: %1; color: white; border-radius: 8px; padding: 2px 8px; }")
                                 .arg(card.isCurrent ? color.name() : QStringLiteral("#8a8f98")));
        header->addWidget(badge);
    }

    // ---- Plain facts ----
    QStringList facts;
    const int snapshots = int(std::count_if(card.rows.cbegin(), card.rows.cend(),
                                            [&timeline](int row) { return !timeline.rows[row].isKept; }));
    facts.append(snapshots == 0 ? tr("No snapshots of its own yet")
                 : snapshots == 1 ? tr("1 snapshot of its own")
                                  : tr("%1 snapshots of its own").arg(snapshots));
    if (!card.startedFrom.isEmpty()) {
        if (card.startedAtSubject.isEmpty())
            facts.append(tr("Started from %1").arg(quoted(card.startedFrom)));
        else
            facts.append(tr("Started from %1 at %2 (%3)")
                             .arg(quoted(card.startedFrom), quoted(card.startedAtSubject),
                                  QLocale().toString(card.startedAt.date(), QLocale::ShortFormat)));
    }
    if (!card.exists) {
        facts.append(card.broughtInto.isEmpty() ? tr("Its snapshots live on in other versions")
                                                : tr("Deleted after it was brought into %1").arg(quoted(card.broughtInto.join(QStringLiteral(", ")))));
    } else if (!card.isCurrent && !currentVersion.isEmpty()) {
        facts.append(card.notInCurrent > 0 ? (card.notInCurrent == 1 ? tr("⚠ 1 snapshot isn't in %1 yet").arg(quoted(currentVersion))
                                                                     : tr("⚠ %1 snapshots aren't in %2 yet").arg(card.notInCurrent).arg(quoted(currentVersion)))
                                           : tr("✔ Everything in it is already in %1").arg(quoted(currentVersion)));
    }
    auto *factsLabel = new QLabel(facts.join(QLatin1Char('\n')), frame);
    factsLabel->setWordWrap(true);
    factsLabel->setForegroundRole(QPalette::PlaceholderText);

    // ---- Buttons ----
    auto *buttons = new QHBoxLayout;
    if (card.exists && !card.isCurrent) {
        auto *switchButton = new QPushButton(tr("Switch to it"), frame);
        switchButton->setToolTip(tr("Work on %1 instead. Your unsaved work is kept safe and comes back when you return.").arg(quoted(card.name)));
        connect(switchButton, &QPushButton::clicked, this, [this, version = card.name] { emit switchRequested(version); });
        buttons->addWidget(switchButton);
        if (!currentVersion.isEmpty()) {
            auto *bringIn = new QPushButton(tr("Bring into %1…").arg(quoted(currentVersion)), frame);
            bringIn->setEnabled(canBringIn && card.notInCurrent > 0);
            bringIn->setToolTip(card.notInCurrent > 0 ? tr("Copy its snapshots into %1. You'll see what comes in first.").arg(quoted(currentVersion))
                                                      : tr("There's nothing new to bring in."));
            connect(bringIn, &QPushButton::clicked, this, [this, version = card.name] { emit bringInRequested(version); });
            buttons->addWidget(bringIn);
        }
    }
    buttons->addStretch();

    // ---- Its snapshots ----
    auto *list = new QListWidget(frame);
    list->setFrameShape(QFrame::NoFrame);
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    list->setWordWrap(true);
    const QDateTime now = QDateTime::currentDateTime();
    for (int row : card.rows) {
        const core::TimelineRow &info = timeline.rows[row];
        auto *item = new QListWidgetItem(list);
        item->setData(kRowRole, row);
        if (info.isKept) {
            item->setText(QStringLiteral("● %1\n%2 · %3").arg(KeptWorkText::title(info.kept), KeptWorkText::reason(info.kept),
                                                             TimelineDelegate::friendlyTime(info.kept.when, now)));
            item->setForeground(QColor(0xd1, 0x4b, 0x4b));
            continue;
        }
        const bool here = row == timeline.headRow;
        item->setText(QStringLiteral("%1%2\n%3 · %4")
                          .arg(here ? tr("▶ You are here · ") : QString(), info.snapshot.subject, info.snapshot.authorName,
                               TimelineDelegate::friendlyTime(info.snapshot.when, now)));
        item->setToolTip(info.snapshot.description);
        if (here) {
            QFont bold = item->font();
            bold.setBold(true);
            item->setFont(bold);
        }
    }
    if (card.rows.isEmpty()) {
        auto *item = new QListWidgetItem(tr("Nothing saved in this version yet."), list);
        item->setFlags(Qt::NoItemFlags);
    }
    connect(list, &QListWidget::currentItemChanged, this, [this, list](QListWidgetItem *item) {
        if (!item || m_selecting || !item->data(kRowRole).isValid())
            return;
        m_selecting = true;
        for (QListWidget *other : std::as_const(m_lists)) {
            if (other != list)
                other->setCurrentRow(-1);
        }
        m_selecting = false;
        emit rowSelected(item->data(kRowRole).toInt());
    });
    connect(list, &QListWidget::customContextMenuRequested, this, [this, list](const QPoint &position) {
        const QListWidgetItem *item = list->itemAt(position);
        if (item && item->data(kRowRole).isValid())
            emit rowMenuRequested(item->data(kRowRole).toInt(), list->viewport()->mapToGlobal(position));
    });
    m_lists.append(list);

    auto *layout = new QVBoxLayout(frame);
    layout->setContentsMargins(12, 10, 12, 10);
    layout->addLayout(header);
    layout->addWidget(factsLabel);
    layout->addLayout(buttons);
    layout->addWidget(list, 1);
    return frame;
}

void VersionCardsWidget::selectRow(int row)
{
    for (QListWidget *list : std::as_const(m_lists)) {
        for (int i = 0; i < list->count(); ++i) {
            if (list->item(i)->data(kRowRole).toInt() == row && list->item(i)->data(kRowRole).isValid()) {
                if (list->currentRow() == i)
                    emit rowSelected(row);
                else
                    list->setCurrentRow(i);
                list->scrollToItem(list->item(i));
                m_scroll->ensureWidgetVisible(list->parentWidget());
                return;
            }
        }
    }
}

} // namespace gitease::ui
