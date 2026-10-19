#pragma once

#include <QHash>
#include <QStringList>

#include <optional>

#include "ui/widgets/ModelMeasure.h"

#include <QWidget>

class QLabel;
class QMenu;
class QQuickWidget;
class QHBoxLayout;
class QSlider;
class QToolButton;

namespace gitease::core {
struct UnityMaterial;
}

namespace gitease::ui {

class SegmentedToggle;

// Two 3D models compared side by side (ui/qml/ModelCompare.qml), turned and zoomed together.
// The scene is Qt Quick 3D; this widget owns the buttons above it, the summary of what changed,
// the animation bar under it (play, which animation, where in it, the bones), and every word and
// colour the scene shows, so the QML file never holds a sentence or a colour.
class ModelCompareView final : public QWidget {
    Q_OBJECT
public:
    explicit ModelCompareView(QWidget *parent = nullptr);

    // An empty file means that side doesn't exist (new or deleted model).
    void showModels(const QString &beforeFile, const QString &afterFile, const QString &beforeTitle,
                    const QString &afterTitle);
    /// Draws the models' parts with the materials a Unity project gives them: `model` is the
    /// model's file in the project, whose .meta and nearby .mat files are read; `assets` the
    /// project's files by id (UnityMaterials::assetsByGuid). An empty `model` draws the materials
    /// the model file itself holds. Call it before showModels, and again when `assets` arrive.
    void setUnityProject(const QString &model, const QHash<QString, QString> &assets);
    // Lets go of both models, for when the preview moves on to something else.
    void clear();
    /// Shows Unity materials on balls: `before` and/or `after` (an empty one has no side). `assets`
    /// finds each texture's file from its id (UnityMaterials::assetsByGuid).
    void showMaterials(const std::optional<core::UnityMaterial> &before, const std::optional<core::UnityMaterial> &after,
                       const QHash<QString, QString> &assets, const QString &beforeTitle, const QString &afterTitle);

    /// How close the camera is, as a share of the fitted view (1 = both models fit); 0 when the
    /// scene could not start.
    qreal currentZoom() const;
    /// Moves the camera to `zoom` times the fitted view; 0 fits both models again.
    void setZoom(qreal zoom);
    /// Puts the Viewer's shared zoom controls at the right end of this view's toolbar.
    void setZoomControls(QWidget *controls);

signals:
    /// The camera moved closer or further, by the wheel, the keys or setZoom.
    void zoomChanged();

private slots:
    // One side's loader finished, with how many bones and animations the model has. A slot,
    // because the scene's QML signal is only known by name.
    void onSideLoaded(bool after, bool ok, const QString &error, int bones, int animations);
    // Shows, hides and fills the animation bar from what the scene knows now.
    void updateAnimationBar();
    // Moves the bar's slider and time to where the animation is now; every frame while it plays.
    void updateAnimationTime();

private:
    struct Side {
        QString file;      // what this side shows, empty when it doesn't exist
        ModelFacts facts;
        int bones = 0;      // from the scene, which reads them as it opens the file
        int animations = 0;
        bool exists = false;
        bool measured = false;
    };

    // Forgets what was known about a side and remembers the file it will show.
    void prepare(Side &side, const QString &file);
    // Measures one side, once the scene has finished opening that same file. Qt Quick 3D's model
    // importer is not safe to run twice at once, so the measuring never overlaps the scene's own
    // import, and never runs on another thread (found 2026-09-29: a debug-build assertion inside
    // the importer when both sides were measured on worker threads while the scene loaded them).
    void measure(bool after);
    // "Size was 2 × 1.5 × 0.8, now 2 × 1.8 × 0.8 · Triangles: was 12, now 40".
    void updateSummary();
    // Finds the Unity materials for one side's parts, off the GUI thread, and hands them to the scene.
    void findUnityMaterials(bool after);
    // Hands the scene the theme's colours and spacing, which may have been reloaded meanwhile.
    void applyTheme();

    // Plays or pauses the animation, or chooses `name` ("" for the rest pose) and plays it.
    void togglePlaying();
    void chooseAnimation(const QString &name);

    QQuickWidget *m_scene;
    QLabel *m_summary;
    QLabel *m_unavailable; // shown instead of the scene when Qt Quick 3D could not start
    QHBoxLayout *m_buttons; ///< the summary and Wireframe, then the zoom controls the Viewer lends it
    SegmentedToggle *m_materialMode; ///< Material or No material, then Light and Wireframe on or off; models and balls alike
    QWidget *m_animationBar;     ///< under the scene, only for models with animations or bones
    QToolButton *m_play;
    QToolButton *m_animationButton; ///< which animation, as a menu of the models' animations
    QMenu *m_animationMenu;
    QSlider *m_animationPosition;
    QLabel *m_animationTime;
    QToolButton *m_bones;
    QStringList m_knownAnimations; ///< the scene's animation names when the bar was last filled
    Side m_before;
    Side m_after;
    QString m_unityModel;              ///< the model's file in its Unity project, or empty
    QHash<QString, QString> m_assets;  ///< that project's files by id
    int m_materialsShown = 0;          ///< counts showMaterials calls, so a late surface map for an earlier one is dropped
};

} // namespace gitease::ui
