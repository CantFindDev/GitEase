#pragma once

#include "core/model/FileDiff.h"

#include <QWidget>

class QLabel;
class QStackedWidget;
class QTextBrowser;
class QToolButton;

namespace gitease::app {
class AppSettings;
}

namespace gitease::ui {

class ImageCompareView;
class ModelCompareView;
class TextDiffView;
class VideoCompareView;

// The preview pane: picks the text view, the picture view or a plain-language message.
class DiffView final : public QWidget {
    Q_OBJECT
public:
    // `settings` remembers whether a kind of file is shown rendered; passing nothing means the
    // choice lasts as long as the window does.
    explicit DiffView(app::AppSettings *settings = nullptr, QWidget *parent = nullptr);

    // The file the preview is about, as a trail of folders ending in its name. An empty path hides
    // the trail, for the moments when nothing is selected.
    void setPath(const QString &repoRelativePath);

    void showMessage(const QString &title, const QString &details = {});
    void showLoading();
    void showDiff(const core::FileDiff &diff);

private:
    // Puts the Rendered / Changes pair on screen for a file GitEase can render, and hides it for
    // everything else.
    void updateRenderToggle();
    // Draws the current file the chosen way.
    void showChosenView();
    // Stops a playing video and lets go of a loaded model, unless that is what `next` is.
    void releaseMedia(QWidget *next);
    // The video and 3D viewers, made the first time one is needed: each starts a media player or a
    // QML engine, which a preview that never shows a video or a model should not pay for.
    VideoCompareView *videoView();
    ModelCompareView *modelView();

    app::AppSettings *m_settings;
    core::FileDiff m_diff;        // what is being shown, so the toggle can redraw it
    bool m_canRender = false;     // this file is one GitEase knows how to render
    bool m_rendered = false;      // and the person wants it rendered rather than as changes
    QWidget *m_header;            // the breadcrumb and the Rendered / Changes pair
    QToolButton *m_renderedButton;
    QToolButton *m_sourceButton;
    QTextBrowser *m_renderedView;
    QLabel *m_breadcrumb; // where the file lives: folder > folder > name
    QLabel *m_caption; // names the two sides when they aren't simply before/now
    QStackedWidget *m_stack;
    QWidget *m_messagePage;
    QLabel *m_messageTitle;
    QLabel *m_messageDetails;
    TextDiffView *m_text;
    ImageCompareView *m_images;
    VideoCompareView *m_video = nullptr;
    ModelCompareView *m_model = nullptr;
};

} // namespace gitease::ui
