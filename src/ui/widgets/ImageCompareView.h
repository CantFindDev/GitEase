#pragma once

#include <QFutureWatcher>
#include <QImage>
#include <QWidget>

namespace gitease::ui {

// "Before" and "Now" pictures side by side, scaled to fit. Images are decoded off the UI thread.
class ImageCompareView final : public QWidget {
    Q_OBJECT
public:
    explicit ImageCompareView(QWidget *parent = nullptr);

    // Empty data means that side doesn't exist (new or deleted file). Sizes are in bytes, -1 = absent.
    void showImages(const QByteArray &before, qint64 beforeSize, const QByteArray &after, qint64 afterSize,
                    const QString &beforeTitle, const QString &afterTitle);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    struct Side {
        bool exists = false;
        bool decoded = false;
        QImage image;
        qint64 bytes = -1;
    };
    using Decoded = std::pair<QImage, QImage>;

    void paintSide(QPainter &painter, const QRect &area, const QString &title, const Side &side) const;

    Side m_before;
    Side m_after;
    bool m_decoding = false;
    QString m_beforeTitle;
    QString m_afterTitle;
    QFutureWatcher<Decoded> m_watcher; // setFuture() drops results of a superseded decode
};

} // namespace gitease::ui
