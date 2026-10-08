#pragma once

#include <QLayout>
#include <QList>

namespace gitease::ui {

/// Lays its widgets out left to right and starts a new line when the next one doesn't fit, so a
/// row of buttons never makes its pane wider than the room it is given (Qt's flow layout example).
class FlowLayout final : public QLayout {
public:
    /// `spacing` is the gap between items, across and down.
    explicit FlowLayout(QWidget *parent, int spacing);
    ~FlowLayout() override;

    /// Ends the current line: what is added next starts on a new one, even when it would fit.
    void addLineBreak();

    void addItem(QLayoutItem *item) override;
    int count() const override;
    QLayoutItem *itemAt(int index) const override;
    QLayoutItem *takeAt(int index) override;
    Qt::Orientations expandingDirections() const override;
    bool hasHeightForWidth() const override;
    int heightForWidth(int width) const override;
    QSize minimumSize() const override;
    QSize sizeHint() const override;
    void setGeometry(const QRect &rect) override;

private:
    /// Places the items inside `rect` (only measures with `testOnly`) and returns the height used.
    int arrange(const QRect &rect, bool testOnly) const;

    QList<QLayoutItem *> m_items;
    int m_spacing;
};

} // namespace gitease::ui
