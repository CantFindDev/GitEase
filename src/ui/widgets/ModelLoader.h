#pragma once

#include <QList>
#include <QPointer>
#include <QStringList>
#include <QUrl>
#include <QVariant>
#include <QVector3D>

// Private Qt Quick 3D: GitEase pins Qt 6.8.3, and a node of the scene's own kind is the only way to
// put an imported model into it (ModelMeasure reads the same importer).
#include <QtQuick3D/private/qquick3dnode_p.h>
#include <QtQuick3D/qquick3dgeometry.h>

class QQuickTimeline;

namespace gitease::ui {

// One 3D model file in a Qt Quick 3D scene: Qt's RuntimeLoader, plus what it leaves out. A skinned
// FBX model is put where its file places it (Qt drops that placement, so it showed tiny, turned
// and at the origin), and the model's animations are held still until chosen and played from outside, so both sides of
// a comparison move together. Registered for QML as GitEase.Models / ModelLoader (not final: QML
// wraps a type it makes in a class of its own).
class ModelLoader : public QQuick3DNode {
    Q_OBJECT
    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY statusChanged)
    Q_PROPERTY(QStringList animations READ animations NOTIFY statusChanged)
    Q_PROPERTY(int boneCount READ boneCount NOTIFY statusChanged)
    Q_PROPERTY(QStringList materials READ materials NOTIFY statusChanged)
    Q_PROPERTY(QString animation READ animation WRITE setAnimation NOTIFY animationChanged)
    Q_PROPERTY(qreal animationLength READ animationLength NOTIFY animationChanged)
    Q_PROPERTY(qreal time READ time WRITE setTime NOTIFY timeChanged)
public:
    enum class Status { Empty, Success, Error };
    Q_ENUM(Status)

    explicit ModelLoader(QQuick3DNode *parent = nullptr);

    /// The model file shown; an empty one shows nothing.
    QUrl source() const { return m_source; }
    /// Opens `source` at once (on this thread: Qt's importer is not safe on two at a time).
    void setSource(const QUrl &source);
    /// Whether the file opened.
    Status status() const { return m_status; }
    /// What went wrong, in Qt's words, for the log only.
    QString errorString() const { return m_error; }
    /// The names of the file's animations, in the file's order.
    QStringList animations() const;
    /// How many bones the model's skins move.
    int boneCount() const { return int(m_bones.size()); }
    /// The names the file gives its materials, each once; every material object is named after its own.
    QStringList materials() const { return m_materials; }

    /// The animation asked for; empty, or a name the file lacks, stands the model in its rest pose.
    QString animation() const { return m_wanted; }
    /// Poses the model by the animation called `name` at the current time, now or once a file
    /// that has it is opened.
    void setAnimation(const QString &name);
    /// How long the chosen animation runs, in milliseconds; 0 without one.
    qreal animationLength() const { return m_current >= 0 ? m_clips[m_current].length : 0.0; }
    /// Where in the animation the model is posed, in milliseconds.
    qreal time() const { return m_time; }
    /// Poses the model at `ms` into the animation; past its end it rests on the last frame.
    void setTime(qreal ms);

    /// Each bone as a line from its parent bone, two points per line, in this node's own coordinates.
    Q_INVOKABLE QList<QVector3D> boneLines() const;

    /// Makes ModelLoader and BoneShapes known to QML; safe to call more than once.
    static void registerTypes();

signals:
    void sourceChanged();
    void statusChanged();
    void animationChanged();
    void timeChanged();
    /// The model moved: a new animation, a new time or a new file.
    void posed();

protected:
    void componentComplete() override;

private:
    struct Clip {
        QString name;
        qreal length = 0;
        QPointer<QQuickTimeline> timeline;
    };
    struct Rest {
        QPointer<QObject> target;
        QByteArray property;
        QVariant value;
    };
    struct Bone {
        QPointer<QQuick3DNode> node;
        int parent = -1; // the nearest bone above it, or -1
    };

    // Throws away what was shown and opens m_source.
    void load();
    // Finds the animation asked for among the file's and poses the model by it.
    void pose();
    // Puts every animated part back the way the file has it, with no animation.
    void restorePose();
    // Applies the chosen animation at m_time.
    void applyPose();

    QUrl m_source;
    Status m_status = Status::Empty;
    QString m_error;
    QPointer<QQuick3DNode> m_root;
    QString m_assetId;
    QList<Clip> m_clips;
    QList<Rest> m_rest;
    QList<Bone> m_bones;
    QStringList m_materials;
    QString m_wanted;
    int m_current = -1; ///< m_wanted's place in m_clips, or -1
    qreal m_time = 0;
};

// The bones of a ModelLoader's model as slim pointed shapes from each bone to the one it hangs
// from, as 3D programs draw them, following the model as it moves; drawn by a Model over the
// surface so the skeleton shows through it.
class BoneShapes : public QQuick3DGeometry {
    Q_OBJECT
    Q_PROPERTY(gitease::ui::ModelLoader *loader READ loader WRITE setLoader NOTIFY loaderChanged)
public:
    explicit BoneShapes(QQuick3DObject *parent = nullptr);

    /// The model whose bones are drawn.
    ModelLoader *loader() const { return m_loader; }
    /// Follows `loader` from now on.
    void setLoader(ModelLoader *loader);

signals:
    void loaderChanged();

private:
    // Reads the bones where they are now.
    void rebuild();

    QPointer<ModelLoader> m_loader;
};

} // namespace gitease::ui
