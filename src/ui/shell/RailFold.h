#pragma once

#include <QAbstractButton>
#include <QStringList>

class QVariantAnimation;

namespace gitease::ui {

// The line over the rail's foldable sections. Folded it is a card of its own, "More sections"
// with a small icon for each section inside, so it is plain that something opens there; open it
// is a quiet "Hide sections" line.
class RailFoldHeader final : public QAbstractButton {
    Q_OBJECT
public:
    explicit RailFoldHeader(QWidget *parent = nullptr);

    void setFolded(bool folded);
    /// The icons of the sections inside, shown while folded.
    void setIcons(const QStringList &icons);
    /// The section inside that is on screen, drawn in the accent colour while folded; empty for none.
    void setCurrentIcon(const QString &icon);
    /// The kept-work dot after the name while folded; `words` says why, empty removes it.
    void setDot(const QString &words);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void updateWords();

    bool m_folded = true;
    QStringList m_icons;
    QString m_currentIcon;
    QString m_dotWords;
};

// The foot of the rail that folds away: a header line and, under it, the sections it hides. The
// profile row stays outside it, so it never folds (docs/ui/04 §9).
class RailFold final : public QWidget {
    Q_OBJECT
public:
    RailFold(QWidget *body, QWidget *parent = nullptr);

    RailFoldHeader *header() const { return m_header; }
    bool folded() const { return m_folded; }
    /// Folds or opens the sections, gliding unless animations are off or `animate` is false.
    void setFolded(bool folded, bool animate = true);

signals:
    /// The header was clicked: the person asked for the sections to fold (`folded`) or open.
    void foldRequested(bool folded);

private:
    RailFoldHeader *m_header;
    QWidget *m_body;
    QVariantAnimation *m_glide;
    bool m_folded = true;
};

} // namespace gitease::ui
