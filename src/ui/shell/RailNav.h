#pragma once

#include <QAbstractButton>
#include <QWidget>

class QButtonGroup;
class QVBoxLayout;

namespace gitease::ui {

// One section in the rail: an icon, a bold name, one muted line saying what is there, and a count.
// The chosen one is raised with a selected outline, like the pinned "Changed files" card in
// docs/ui/04 §7.
class RailNavCard final : public QAbstractButton {
    Q_OBJECT
public:
    explicit RailNavCard(QWidget *parent = nullptr);

    void setTitle(const QString &title);
    void setHint(const QString &hint);
    // A count on the right; `attention` draws it in the "changed" colour, for work waiting to be saved.
    void setBadge(const QString &badge, bool attention);
    void setIconName(const QString &name);
    /// A small kept-work dot right after the name, with no number: "there is something here".
    /// `words` says the same for the tooltip and screen readers; empty `words` removes the dot.
    void setDot(const QString &words);
    // One line only, the explanation left to the tooltip, for sections at the foot of the rail.
    void setCompact(bool compact);
    /// The ui::Shortcuts id that reaches this section, named in the tooltip.
    void setShortcutId(const QString &id);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_hint;
    QString m_badge;
    QString m_iconName;
    bool m_attention = false;
    bool m_compact = false;
    QString m_shortcutId;
    QString m_dotWords; ///< what the dot means, in words; no dot while empty
};

// The rail's list of sections -- Changed files, History, All versions, Put aside, Help -- which is
// what the big tabs were, stood on end and made quieter (docs/ui/03 §3). Same interface as the big
// tabs, so the page drives either the same way.
class RailNav final : public QWidget {
    Q_OBJECT
public:
    explicit RailNav(QWidget *parent = nullptr);

    int addTab(const QString &title, const QString &hint, const QString &iconName = {});
    void setTitle(int index, const QString &title);
    void setHint(int index, const QString &hint);
    void setBadge(int index, const QString &badge, bool attention = false);
    // Draws a card's icon in a colour of its own ("Changed files" in the changed colour).
    void setIconColor(int index, const QString &colorToken);
    // Leaves a section out of the list while it stays a section the page can choose, for sections
    // the rail shows in another way (the timeline list, the All versions switch).
    void setCardVisible(int index, bool visible);
    /// Names the shortcut that reaches section `index` in its tooltip.
    void setShortcutId(int index, const QString &id);
    /// Shows the kept-work dot after section `index`'s name (RailNavCard::setDot).
    void setDot(int index, const QString &words);
    /// Hands section `index`'s card to the caller to place elsewhere; it stays one of these sections.
    QWidget *takeCard(int index);
    /// Section `index`'s card, wherever it is placed; null for no such section.
    QWidget *card(int index) const { return m_cards.value(index); }
    /// How many tabs there are.
    int count() const { return int(m_cards.size()); }
    // Makes every card one line high (see RailNavCard::setCompact).
    void setCompact(bool compact);

    int currentIndex() const;
    void setCurrentIndex(int index);

signals:
    void currentChanged(int index);

private:
    QList<RailNavCard *> m_cards;
    QButtonGroup *m_group;
    QVBoxLayout *m_layout;
};

} // namespace gitease::ui
