#pragma once

#include "platform/IPlatform.h"

#include <QWidget>

class QLabel;
class QPushButton;
class QSpacerItem;

namespace gitease::ui {

// Shown while looking for git, and when git is missing or too old.
class GitMissingPage final : public QWidget {
    Q_OBJECT
public:
    explicit GitMissingPage(QWidget *parent = nullptr);

    void showSearching();
    void showMissing(const platform::GitInstallHelp &help);
    void showTooOld(const platform::GitInstallHelp &help, const QString &foundVersion,
                    const QString &requiredVersion);

signals:
    void checkAgainRequested();

protected:
    /// Grows the words, buttons and gaps with the window (pageScale).
    void resizeEvent(QResizeEvent *event) override;

private:
    /// Sets every font, width and gap for `scale`.
    void applyScale(double scale);
    void showHelp(const QString &title, const QString &intro, const platform::GitInstallHelp &help);

    QLabel *m_title;
    QLabel *m_body;
    QPushButton *m_downloadButton;
    QPushButton *m_checkAgainButton;
    QWidget *m_column = nullptr;  ///< the words and buttons, as wide as the page's scale allows
    QSpacerItem *m_gap = nullptr; ///< between the words and the buttons, grown with the page
    QUrl m_downloadUrl;
};

} // namespace gitease::ui
