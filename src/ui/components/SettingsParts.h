#pragma once

#include <QWidget>

class QLabel;

namespace gitease::ui {

/// A settings section's rows on one raised, rounded surface, a thin line between each two
/// (Settings and Project settings, docs/07 "Depth").
class SettingsCard final : public QWidget {
public:
    using QWidget::QWidget;
    /// Outlines the card in `token` instead of the quiet line (the red danger zone).
    void setOutlineToken(const QString &token) { m_outline = token; update(); }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_outline;
};

/// A muted, wrapped line of explanation in the type size `fontToken`.
QLabel *mutedLabel(const QString &text, const QString &fontToken, QWidget *parent);

/// One settings row: `label` with `hint` under it on the left, `control` on the right. The control
/// is moved into the row and gets the label as its accessible name and the hint as its tooltip.
QWidget *makeSettingsRow(QWidget *parent, const QString &label, const QString &hint, QWidget *control);

} // namespace gitease::ui
