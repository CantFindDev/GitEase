#pragma once

#include <QWidget>

class QHBoxLayout;
class QLabel;
class QPushButton;

namespace gitease::ui {

// A colored strip with a message and action buttons, e.g. "You're looking at an old snapshot [Return]".
class NoticeBar final : public QWidget {
    Q_OBJECT
public:
    enum class Tone { Info, Warning, Neutral };

    explicit NoticeBar(Tone tone, QWidget *parent = nullptr);

    void setText(const QString &text);
    // The logical icon name in front of the message. Each tone has one already; this replaces it.
    void setIconName(const QString &name);
    QPushButton *addButton(const QString &text);
    void clearButtons();

protected:
    void showEvent(QShowEvent *event) override;

private:
    // Paints the icon in the tone's own colour at the size the text is.
    void refreshIcon();

    Tone m_tone;
    QString m_iconName;
    QLabel *m_icon;
    QLabel *m_text;
    QHBoxLayout *m_buttons;
};

} // namespace gitease::ui
