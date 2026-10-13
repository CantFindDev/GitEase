#pragma once

#include "core/model/FileChange.h"
#include "ui/components/Paint.h"
#include "ui/theme/Mascot.h"

#include <QLabel>
#include <QWidget>

class QHBoxLayout;
class QVBoxLayout;

namespace gitease::ui {

class PillButton;

// The title row of a pane: an icon, the title in the title size, an optional muted line under it,
// and a slot on the right for the pane's own buttons (docs/ui/07 §1).
class PaneHeader final : public QWidget {
    Q_OBJECT
public:
    PaneHeader(const QString &iconName, const QString &title, QWidget *parent = nullptr);

    void setTitle(const QString &title);
    void setSubtitle(const QString &subtitle);
    void setIconName(const QString &iconName, const QString &colorToken = QStringLiteral("color.text.primary"));

    // Adds a widget to the right-hand action slot, in order.
    void addAction(QWidget *widget);

private:
    QLabel *m_icon;
    QLabel *m_title;
    QLabel *m_subtitle;
    QHBoxLayout *m_actions;
};

/// A raised, rounded surface that holds other widgets, painted from the card tokens (docs/ui/07 §0).
class Card final : public QWidget {
    Q_OBJECT
public:
    explicit Card(QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
};

// A small, bold, muted heading over a group ("VERSIONS", "PUT ASIDE"). The capitals come from the
// wording file, never from code, because upper-casing is language-specific (docs/ui/10 §1).
class SectionLabel final : public QLabel {
    Q_OBJECT
public:
    explicit SectionLabel(const QString &text, QWidget *parent = nullptr);
};

/// A calm empty screen: the capybara, a title, one or two sentences on what to do next and at most
/// one button, together on a card in the middle. Never an error colour (docs/ui/07 §1).
class EmptyState final : public QWidget {
    Q_OBJECT
public:
    EmptyState(MascotFace face, const QString &title, const QString &body, QWidget *parent = nullptr);

    void setText(const QString &title, const QString &body);
    /// Changes the capybara's face, for a screen whose message changes.
    void setFace(MascotFace face);

    // Adds the one button; returns it so the caller can connect it.
    PillButton *setButton(const QString &text, const QString &iconName = {});

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QWidget *m_box;
    QLabel *m_picture;
    QLabel *m_title;
    QLabel *m_body;
    QVBoxLayout *m_layout;
    PillButton *m_button = nullptr;
};

// A small rounded label ("default", "not online yet", "You are here", a version's name with its dot).
class Chip final : public QWidget {
    Q_OBJECT
public:
    Chip(const QString &text, ChipStyle style, QWidget *parent = nullptr);

    void setText(const QString &text);
    // The version colour for ChipStyle::Version.
    void setDotColor(const QColor &color);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_text;
    ChipStyle m_style;
    QColor m_dot;
};

// A number in a small pill, for counts next to sections and tabs. Hidden while the count is zero.
class CountBadge final : public QWidget {
    Q_OBJECT
public:
    explicit CountBadge(QWidget *parent = nullptr);

    void setCount(int count);
    int count() const { return m_count; }

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    int m_count = 0;
};

// A person's round avatar: their initials on their own stable colour. Its accessible name is the
// person's name, since the letters alone say little.
class Avatar final : public QWidget {
    Q_OBJECT
public:
    // `sizeToken` is one of "sm", "md", "lg" from the theme's avatar sizes.
    Avatar(const QString &name, const QString &email, const QString &sizeToken = QStringLiteral("sm"),
           QWidget *parent = nullptr);

    void setPerson(const QString &name, const QString &email);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_name;
    QString m_email;
    QString m_sizeToken;
};

// The small mark for a kind of change: a shape in the state's colour, with the state's word as
// its tooltip and accessible name, so the colour is never the only cue (docs/07).
class StatusGlyph final : public QWidget {
    Q_OBJECT
public:
    StatusGlyph(core::ChangeKind kind, const QString &word, QWidget *parent = nullptr);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    core::ChangeKind m_kind;
};

} // namespace gitease::ui
