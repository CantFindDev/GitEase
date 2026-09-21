#pragma once

#include <QAbstractButton>
#include <QWidget>

class QButtonGroup;

namespace gitease::ui {

// One large tab: a bold title, a short explanation underneath and an optional count badge.
class BigTab final : public QAbstractButton {
    Q_OBJECT
public:
    explicit BigTab(QWidget *parent = nullptr);

    void setTitle(const QString &title);
    void setHint(const QString &hint);
    void setBadge(const QString &badge, bool attention);
    // The logical icon name drawn in front of the title (ui/theme/Icons), or empty for none.
    void setIconName(const QString &name);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    QFont titleFont() const;
    QFont hintFont() const;

    QString m_hint;
    QString m_badge;
    QString m_iconName;
    bool m_attention = false;
    bool m_hovered = false;
};

// A row of big tabs that are hard to miss, for people who don't know what a "tab" is.
class BigTabBar final : public QWidget {
    Q_OBJECT
public:
    explicit BigTabBar(QWidget *parent = nullptr);

    int addTab(const QString &title, const QString &hint, const QString &iconName = {});
    void setTitle(int index, const QString &title);
    void setHint(int index, const QString &hint);
    void setBadge(int index, const QString &badge, bool attention = false);

    int currentIndex() const;
    void setCurrentIndex(int index);

signals:
    void currentChanged(int index);

private:
    QList<BigTab *> m_tabs;
    QButtonGroup *m_group;
};

} // namespace gitease::ui
