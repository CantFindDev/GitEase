#pragma once

#include "core/model/FileDiff.h"

#include <QWidget>

class QLabel;
class QStackedWidget;

namespace gitease::ui {

class ImageCompareView;
class TextDiffView;

// The preview pane: picks the text view, the picture view or a plain-language message.
class DiffView final : public QWidget {
    Q_OBJECT
public:
    explicit DiffView(QWidget *parent = nullptr);

    // The file the preview is about, as a trail of folders ending in its name. An empty path hides
    // the trail, for the moments when nothing is selected.
    void setPath(const QString &repoRelativePath);

    void showMessage(const QString &title, const QString &details = {});
    void showLoading();
    void showDiff(const core::FileDiff &diff);

private:
    QLabel *m_breadcrumb; // where the file lives: folder > folder > name
    QLabel *m_caption; // names the two sides when they aren't simply before/now
    QStackedWidget *m_stack;
    QWidget *m_messagePage;
    QLabel *m_messageTitle;
    QLabel *m_messageDetails;
    TextDiffView *m_text;
    ImageCompareView *m_images;
};

} // namespace gitease::ui
