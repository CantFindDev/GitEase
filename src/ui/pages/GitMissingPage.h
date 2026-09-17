#pragma once

#include "platform/IPlatform.h"

#include <QWidget>

class QLabel;
class QPushButton;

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

private:
    void showHelp(const QString &title, const QString &intro, const platform::GitInstallHelp &help);

    QLabel *m_title;
    QLabel *m_body;
    QPushButton *m_downloadButton;
    QPushButton *m_checkAgainButton;
    QUrl m_downloadUrl;
};

} // namespace gitease::ui
