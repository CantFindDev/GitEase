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
    QPushButton *addButton(const QString &text);
    void clearButtons();

private:
    QLabel *m_text;
    QHBoxLayout *m_buttons;
};

} // namespace gitease::ui
