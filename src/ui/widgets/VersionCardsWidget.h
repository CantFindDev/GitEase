#pragma once

#include "core/history/VersionCards.h"

#include <QWidget>

class QHBoxLayout;
class QListWidget;
class QScrollArea;

namespace gitease::ui {

// "All versions" as side-by-side cards: each version with its own snapshots (newest on top), where it
// started, whether its work is already in the version you're on, and buttons to switch or bring it in.
class VersionCardsWidget final : public QWidget {
    Q_OBJECT
public:
    explicit VersionCardsWidget(QWidget *parent = nullptr);

    void setCards(const core::Timeline &timeline, const QList<core::VersionCard> &cards, const QString &currentVersion,
                  bool canBringIn);
    void selectRow(int row);

signals:
    void rowSelected(int row);
    void rowMenuRequested(int row, const QPoint &globalPosition);
    void switchRequested(const QString &version);
    void bringInRequested(const QString &version);

private:
    QWidget *createCard(const core::Timeline &timeline, const core::VersionCard &card, const QString &currentVersion,
                        bool canBringIn);

    QScrollArea *m_scroll;
    QWidget *m_strip;
    QHBoxLayout *m_layout;
    QList<QListWidget *> m_lists;
    bool m_selecting = false;
};

} // namespace gitease::ui
