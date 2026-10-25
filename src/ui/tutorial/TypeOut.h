#pragma once

#include <QObject>
#include <QString>

#include <functional>

class QTimer;

namespace gitease::ui {

/// Shows words a letter at a time (docs/07, Tutorial): the bubble's text and the words the tutorial
/// writes into a field itself both type out through this, at the one speed kLetterMs.
class TypeOut final : public QObject {
    Q_OBJECT
public:
    /// How long each letter takes to appear: the tutorial's one typing speed.
    static constexpr int kLetterMs = 22;

    explicit TypeOut(QObject *parent = nullptr);

    /// Types `text` out, handing `show` the part shown so far after every letter; `show` gets "" first.
    void start(const QString &text, std::function<void(const QString &shown)> show);
    /// Shows the rest at once and says finished.
    void finish();
    /// Stops where it is, without showing the rest or saying finished.
    void stop();
    bool isRunning() const;

signals:
    /// All of the text is shown, typed out or finished early.
    void finished();

private:
    /// Shows one more letter, a surrogate pair as one.
    void step();

    QTimer *m_timer;
    QString m_text;
    qsizetype m_shown = 0;
    std::function<void(const QString &)> m_show;
};

} // namespace gitease::ui
