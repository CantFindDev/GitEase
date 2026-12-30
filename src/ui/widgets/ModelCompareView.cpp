#include "ui/widgets/ModelCompareView.h"
#include "core/i18n/Localization.h"
#include "core/log/Log.h"
#include "core/fs/PreviewFiles.h"
#include "core/preview/UnityMaterial.h"
#include "ui/components/Inputs.h"
#include "ui/preview/SurfaceMap.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/ModelLoader.h"

#include <QBuffer>
#include <QColor>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QPointer>
#include <QtConcurrent/QtConcurrentRun>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QMetaObject>
#include <QQmlError>
#include <QQmlProperty>
#include <QQuickItem>
#include <QQuickWidget>
#include <QUrl>
#include <QVector2D>
#include <QVector3D>
#include <QVBoxLayout>
#include <QTimer>

#include <algorithm>

namespace gitease::ui {
namespace {

// "2 × 1.5 × 0.8": a model's width, height and depth, in whatever units it was made in.
QString dimensions(const ModelFacts &facts)
{
    const QLocale locale;
    const QVector3D size = facts.maximum - facts.minimum;
    const auto number = [&locale](float value) { return locale.toString(double(value), 'g', 3); };
    return core::L(QStringLiteral("modelCompare.dimensions"),
                   {{QStringLiteral("x"), number(size.x())},
                    {QStringLiteral("y"), number(size.y())},
                    {QStringLiteral("z"), number(size.z())}});
}

// "0:01.2": where in an animation, to a tenth of a second.
QString clock(qreal ms)
{
    const qint64 tenths = qint64(std::max<qreal>(ms, 0) / 100);
    const qint64 minutes = tenths / 600;
    const qint64 seconds = tenths / 10 % 60;
    return QStringLiteral("%1:%2%3%4")
        .arg(minutes)
        .arg(seconds, 2, 10, QLatin1Char('0'))
        .arg(QLocale().decimalPoint())
        .arg(tenths % 10);
}

// The animation chosen last, whether the rest pose was, and whether it played, kept for every
// model shown until GitEase closes, like the viewer's other choices.
QString s_chosenAnimation;
bool s_restPose = false;
bool s_playing = true;

// What the scene needs to draw a Unity material (on a ball or on a model's part), with each texture
// found through its id; a texture that isn't in the project (or isn't a picture Qt reads) is left off.
// With `surface`, the metallic, smoothness and occlusion maps are made into the one picture Qt reads
// them from, and the detail maps laid over the base and normal maps (SurfaceMap), which reads
// files: only off the GUI thread.
QVariantMap lookOf(const core::UnityMaterial &material, const QHash<QString, QString> &assets, bool surface)
{
    const auto picture = [&assets](const core::UnityTexture &texture) -> QVariant {
        const QString file = assets.value(texture.guid);
        return !file.isEmpty() && QFileInfo::exists(file) ? QVariant(QUrl::fromLocalFile(file)) : QVariant();
    };
    const auto colour = [](const core::UnityColor &c) { return QColor::fromRgbF(float(c.r), float(c.g), float(c.b), float(c.a)); };
    QVariantMap map;
    // The alpha goes in as `opacity`, and only for a see-through surface: Qt multiplies the colour's too.
    map.insert(QStringLiteral("baseColor"), colour({material.baseColor.r, material.baseColor.g, material.baseColor.b, 1.0}));
    map.insert(QStringLiteral("baseMap"), picture(material.baseMap));
    map.insert(QStringLiteral("tiling"), QVector2D(float(material.baseMap.scale.x()), float(material.baseMap.scale.y())));
    map.insert(QStringLiteral("offset"), QVector2D(float(material.baseMap.offset.x()), float(material.baseMap.offset.y())));
    map.insert(QStringLiteral("normalMap"), picture(material.normalMap));
    map.insert(QStringLiteral("normalStrength"), material.normalStrength);
    map.insert(QStringLiteral("emission"), colour(material.emission));
    map.insert(QStringLiteral("emissionMap"), picture(material.emissionMap));
    map.insert(QStringLiteral("metalness"), material.metallic);
    map.insert(QStringLiteral("roughness"), 1.0 - material.smoothness);
    map.insert(QStringLiteral("heightMap"), picture(material.heightMap));
    map.insert(QStringLiteral("height"), material.height);
    map.insert(QStringLiteral("unlit"), material.unlit);
    map.insert(QStringLiteral("opacity"), material.transparent ? material.opacity : 1.0);
    map.insert(QStringLiteral("alphaMode"), material.transparent ? QStringLiteral("blend")
                                            : material.cutout    ? QStringLiteral("mask")
                                                                 : QStringLiteral("opaque"));
    map.insert(QStringLiteral("cutoff"), material.cutoff);
    map.insert(QStringLiteral("doubleSided"), material.doubleSided);
    map.insert(QStringLiteral("specular"), material.specular);
    map.insert(QStringLiteral("specularColor"), colour(material.specularColor));
    map.insert(QStringLiteral("specularMap"), picture(material.specularMap));
    map.insert(QStringLiteral("glossiness"), material.smoothness);
    map.insert(QStringLiteral("coat"), material.coat);
    map.insert(QStringLiteral("coatRoughness"), 1.0 - material.coatSmoothness);
    map.insert(QStringLiteral("coatMap"), picture(material.coatMap));
    if (surface) {
        // Each made picture is stored as a file for Qt's Texture to read, under `key`.
        const auto keep = [&map](const QImage &made, const char *key) {
            QByteArray png;
            QBuffer buffer(&png);
            if (made.isNull() || !buffer.open(QIODevice::WriteOnly) || !made.save(&buffer, "PNG"))
                return false;
            const QString file = core::PreviewFiles::store(png, QStringLiteral("png"));
            if (file.isEmpty())
                return false;
            map.insert(QString::fromLatin1(key), QUrl::fromLocalFile(file));
            return true;
        };
        keep(SurfaceMap::make(material, assets), "surfaceMap");
        keep(SurfaceMap::base(material, assets), "baseMap");
        // The made normal map has its strength in it already.
        if (keep(SurfaceMap::normal(material, assets), "normalMap"))
            map.insert(QStringLiteral("normalStrength"), 1.0);
    }
    return map;
}

// "12,400": a count grouped the way the person's language groups it.
QString grouped(qint64 count)
{
    return QLocale().toString(count);
}

} // namespace

ModelCompareView::ModelCompareView(QWidget *parent)
    : QWidget(parent)
    , m_scene(new QQuickWidget(this))
    , m_summary(new QLabel(this))
    , m_unavailable(new QLabel(this))
    , m_materialMode(new SegmentedToggle(this))
    , m_animationBar(new QWidget(this))
    , m_play(new QToolButton(m_animationBar))
    , m_animationButton(new QToolButton(m_animationBar))
    , m_animationMenu(new QMenu(m_animationButton))
    , m_animationPosition(new QSlider(Qt::Horizontal, m_animationBar))
    , m_animationTime(new QLabel(m_animationBar))
    , m_bones(new QToolButton(m_animationBar))
{
    ModelLoader::registerTypes();
    // Material or No material slides; Light and Wireframe turn on and off beside it, in any mix. The
    // choices hold for every model shown until GitEase closes.
    static int chosenSurface = 0;
    static bool chosenLight = true;
    static bool chosenWireframe = false;
    static bool chosenBones = false;
    m_materialMode->addOption(QStringLiteral("material"), core::L(QStringLiteral("modelCompare.material")));
    m_materialMode->addOption(QStringLiteral("clay"), core::L(QStringLiteral("modelCompare.noMaterial")));
    const int light = m_materialMode->addToggle(QStringLiteral("sun"), core::L(QStringLiteral("modelCompare.light")));
    const int wireframe = m_materialMode->addToggle(QStringLiteral("wireframe"), core::L(QStringLiteral("modelCompare.wireframe")));
    m_materialMode->setToolTip(core::L(QStringLiteral("modelCompare.materialHint")));
    m_materialMode->setAccessibleName(core::L(QStringLiteral("modelCompare.materialHint")));
    m_materialMode->setCurrentIndex(chosenSurface);
    m_materialMode->setToggled(light, chosenLight);
    m_materialMode->setToggled(wireframe, chosenWireframe);
    m_summary->setForegroundRole(QPalette::PlaceholderText);
    m_summary->setWordWrap(true);
    m_summary->setTextFormat(Qt::RichText);
    m_summary->setToolTip(core::L(QStringLiteral("modelCompare.stat.hint")));
    m_unavailable->setAlignment(Qt::AlignCenter);
    m_unavailable->setWordWrap(true);
    m_unavailable->setForegroundRole(QPalette::PlaceholderText);
    m_unavailable->setText(core::L(QStringLiteral("modelCompare.unavailable")));
    m_unavailable->hide();

    m_scene->setResizeMode(QQuickWidget::SizeRootObjectToView);
    m_scene->setFocusPolicy(Qt::StrongFocus);
    m_scene->setAccessibleName(core::L(QStringLiteral("modelCompare.accessibleName")));
    m_scene->setToolTip(core::L(QStringLiteral("modelCompare.howToMove")));
    m_scene->setSource(QUrl(QStringLiteral("qrc:/gitease/ModelCompare.qml")));
    if (m_scene->status() != QQuickWidget::Ready || !m_scene->rootObject()) {
        // Missing Qt Quick 3D files in an installed copy: say so instead of an empty box.
        for (const QQmlError &error : m_scene->errors())
            qCWarning(core::logUi).noquote() << "3D viewer:" << error.toString();
        m_scene->hide();
        m_unavailable->show();
        m_materialMode->setEnabled(false);
    } else {
        QQuickItem *root = m_scene->rootObject();
        connect(root, SIGNAL(sideLoaded(bool, bool, QString, int, int)), this,
                SLOT(onSideLoaded(bool, bool, QString, int, int)));
        root->setProperty("useMaterials", chosenSurface == 0);
        root->setProperty("lit", chosenLight);
        root->setProperty("wireframe", chosenWireframe);
        connect(m_materialMode, &SegmentedToggle::currentIndexChanged, this, [root](int surface) {
            chosenSurface = surface;
            root->setProperty("useMaterials", surface == 0);
        });
        connect(m_materialMode, &SegmentedToggle::toggled, this, [root, light](int index, bool on) {
            if (index == light) {
                chosenLight = on;
                root->setProperty("lit", on);
            } else {
                chosenWireframe = on;
                root->setProperty("wireframe", on);
            }
        });
        QQmlProperty(root, QStringLiteral("zoom")).connectNotifySignal(this, SIGNAL(zoomChanged()));
        root->setProperty("showBones", chosenBones);
        for (const char *name : {"animationNames", "animationName", "playing", "boneCount"})
            QQmlProperty(root, QString::fromLatin1(name)).connectNotifySignal(this, SLOT(updateAnimationBar()));
        for (const char *name : {"animationLength", "animationTime"})
            QQmlProperty(root, QString::fromLatin1(name)).connectNotifySignal(this, SLOT(updateAnimationTime()));
    }

    // The animation bar: play, which animation, where in it, and the bones, like the video player's.
    m_play->setAutoRaise(true);
    m_play->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_play->setToolTip(core::L(QStringLiteral("modelCompare.playHint")));
    connect(m_play, &QToolButton::clicked, this, &ModelCompareView::togglePlaying);
    m_animationButton->setAutoRaise(true);
    m_animationButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_animationButton->setIcon(themeIcon(QStringLiteral("animation")));
    m_animationButton->setPopupMode(QToolButton::InstantPopup);
    m_animationButton->setMenu(m_animationMenu);
    m_animationButton->setToolTip(core::L(QStringLiteral("modelCompare.animationHint")));
    m_animationButton->setAccessibleName(core::L(QStringLiteral("modelCompare.animation")));
    m_animationPosition->setAccessibleName(core::L(QStringLiteral("modelCompare.position")));
    m_animationPosition->setToolTip(core::L(QStringLiteral("modelCompare.positionHint")));
    m_animationPosition->setSingleStep(100);
    m_animationPosition->setPageStep(1000);
    connect(m_animationPosition, &QSlider::valueChanged, this, [this](int ms) {
        if (QQuickItem *root = m_scene->rootObject())
            root->setProperty("animationTime", qreal(ms));
    });
    m_animationTime->setForegroundRole(QPalette::PlaceholderText);
    m_animationTime->setFont(themeMonoFont(QStringLiteral("sm")));
    m_bones->setAutoRaise(true);
    m_bones->setCheckable(true);
    m_bones->setChecked(chosenBones);
    m_bones->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_bones->setIcon(themeIcon(QStringLiteral("bones")));
    m_bones->setText(core::L(QStringLiteral("modelCompare.bones")));
    m_bones->setToolTip(core::L(QStringLiteral("modelCompare.bonesHint")));
    connect(m_bones, &QToolButton::toggled, this, [this](bool on) {
        chosenBones = on;
        if (QQuickItem *root = m_scene->rootObject())
            root->setProperty("showBones", on);
    });
    auto *animation = new QHBoxLayout(m_animationBar);
    const int barMargin = themeSpace(QStringLiteral("md"));
    animation->setContentsMargins(barMargin, 0, barMargin, themeSpace(QStringLiteral("xs")));
    animation->setSpacing(themeSpace(QStringLiteral("sm")));
    animation->addWidget(m_play);
    animation->addWidget(m_animationButton);
    animation->addWidget(m_animationPosition, 1);
    animation->addWidget(m_animationTime);
    animation->addWidget(m_bones);
    animation->addStretch(); // keeps Bones at the left when a model has bones but no animation
    m_animationBar->hide();

    m_buttons = new QHBoxLayout;
    auto *buttons = m_buttons;
    const int margin = themeSpace(QStringLiteral("md"));
    buttons->setContentsMargins(margin, themeSpace(QStringLiteral("xs")), margin, 0);
    buttons->setSpacing(themeSpace(QStringLiteral("xs")));
    // How surfaces are drawn on the left, the Viewer's zoom on the right, and the triangle and size
    // figures on a line of their own under them, so neither squeezes the other.
    buttons->addWidget(m_materialMode);
    buttons->addStretch(1);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("xs")));
    layout->addLayout(buttons);
    m_summary->setContentsMargins(margin, 0, margin, 0);
    layout->addWidget(m_summary);
    layout->addWidget(m_scene, 1);
    layout->addWidget(m_unavailable, 1);
    layout->addWidget(m_animationBar);
}

void ModelCompareView::showModels(const QString &beforeFile, const QString &afterFile, const QString &beforeTitle,
                                  const QString &afterTitle)
{
    ++m_materialsShown;
    prepare(m_before, beforeFile);
    prepare(m_after, afterFile);
    updateSummary();

    QQuickItem *root = m_scene->rootObject();
    if (!root)
        return;
    applyTheme();
    const QString loading = core::L(QStringLiteral("modelCompare.loading"));
    // A new or deleted model has one side, and that side gets the whole width.
    root->setProperty("beforeTitle", m_after.exists ? beforeTitle : core::L(QStringLiteral("modelCompare.deletedModel")));
    root->setProperty("afterTitle", m_before.exists ? afterTitle : core::L(QStringLiteral("modelCompare.newModel")));
    root->setProperty("beforeMessage", m_before.exists ? loading : QString());
    root->setProperty("afterMessage", m_after.exists ? loading : QString());
    root->setProperty("beforeSphere", QVariant());
    root->setProperty("afterSphere", QVariant());
    root->setProperty("animationTime", 0.0);
    root->setProperty("beforeSource", m_before.exists ? QUrl::fromLocalFile(beforeFile) : QUrl());
    root->setProperty("afterSource", m_after.exists ? QUrl::fromLocalFile(afterFile) : QUrl());
    QMetaObject::invokeMethod(root, "fit");
}

void ModelCompareView::showMaterials(const std::optional<core::UnityMaterial> &before, const std::optional<core::UnityMaterial> &after,
                                     const QHash<QString, QString> &assets, const QString &beforeTitle, const QString &afterTitle)
{
    prepare(m_before, {});
    prepare(m_after, {});
    m_summary->clear();
    QQuickItem *root = m_scene->rootObject();
    if (!root)
        return;
    applyTheme();
    const auto look = [&assets](const core::UnityMaterial &material) { return lookOf(material, assets, false); };
    const int shown = ++m_materialsShown;
    root->setProperty("beforeSource", QUrl());
    root->setProperty("afterSource", QUrl());
    root->setProperty("beforeTitle", after ? beforeTitle : core::L(QStringLiteral("modelCompare.deletedMaterial")));
    root->setProperty("afterTitle", before ? afterTitle : core::L(QStringLiteral("modelCompare.newMaterial")));
    root->setProperty("beforeMessage", QString());
    root->setProperty("afterMessage", QString());
    root->setProperty("beforeSphere", before ? QVariant(look(*before)) : QVariant());
    root->setProperty("afterSphere", after ? QVariant(look(*after)) : QVariant());
    // Qt's ball is 100 units across.
    for (const bool side : {false, true}) {
        if (side ? after.has_value() : before.has_value())
            QMetaObject::invokeMethod(root, "setExtent", Q_ARG(QVariant, side), Q_ARG(QVariant, QVector3D(-50, -50, -50)),
                                      Q_ARG(QVariant, QVector3D(50, 50, 50)));
    }
    QMetaObject::invokeMethod(root, "fit");

    // The balls show at once; their made maps (SurfaceMap) follow from the background.
    for (const bool side : {false, true}) {
        const std::optional<core::UnityMaterial> &material = side ? after : before;
        if (!material || !SurfaceMap::needed(*material))
            continue;
        auto *watcher = new QFutureWatcher<QVariantMap>(this);
        connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher, side, shown] {
            watcher->deleteLater();
            if (QQuickItem *scene = m_scene->rootObject(); scene && shown == m_materialsShown)
                scene->setProperty(side ? "afterSphere" : "beforeSphere", watcher->result());
        });
        const core::UnityMaterial copy = *material;
        watcher->setFuture(QtConcurrent::run([copy, assets] { return lookOf(copy, assets, true); }));
    }
}

void ModelCompareView::setUnityProject(const QString &model, const QHash<QString, QString> &assets)
{
    const bool more = model == m_unityModel && assets.size() != m_assets.size();
    m_unityModel = model;
    m_assets = assets;
    // The project's files arrived after the models opened: dress them now.
    if (more) {
        findUnityMaterials(false);
        findUnityMaterials(true);
    }
}

void ModelCompareView::findUnityMaterials(bool after)
{
    QQuickItem *root = m_scene->rootObject();
    const Side &side = after ? m_after : m_before;
    if (!root || !side.exists || m_unityModel.isEmpty() || m_assets.isEmpty())
        return;
    QVariant names;
    QMetaObject::invokeMethod(root, "materialNames", Q_RETURN_ARG(QVariant, names), Q_ARG(QVariant, after));
    const QStringList wanted = names.toStringList();
    if (wanted.isEmpty())
        return;
    const QString file = side.file;
    const QString model = m_unityModel;
    const QHash<QString, QString> assets = m_assets;
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this, [this, watcher, after, file] {
        watcher->deleteLater();
        QQuickItem *scene = m_scene->rootObject();
        if (!scene || (after ? m_after : m_before).file != file)
            return;
        QMetaObject::invokeMethod(scene, "setLooks", Q_ARG(QVariant, after), Q_ARG(QVariant, watcher->result()));
    });
    watcher->setFuture(QtConcurrent::run([model, wanted, assets] {
        const QHash<QString, core::UnityMaterial> found = core::UnityMaterials::forModel(model, wanted, assets);
        QVariantMap looks;
        for (auto it = found.cbegin(); it != found.cend(); ++it)
            looks.insert(it.key(), lookOf(it.value(), assets, true));
        return looks;
    }));
}

void ModelCompareView::clear()
{
    ++m_materialsShown;
    if (QQuickItem *root = m_scene->rootObject()) {
        root->setProperty("beforeSphere", QVariant());
        root->setProperty("afterSphere", QVariant());
        root->setProperty("beforeSource", QUrl());
        root->setProperty("afterSource", QUrl());
    }
}

void ModelCompareView::prepare(Side &side, const QString &file)
{
    side.file = file;
    side.exists = !file.isEmpty();
    side.measured = false;
    side.facts = {};
    side.bones = 0;
    side.animations = 0;
}

void ModelCompareView::measure(bool after)
{
    Side &side = after ? m_after : m_before;
    if (!side.exists || side.measured)
        return;
    side.facts = measureModel(side.file);
    side.measured = true;
    QQuickItem *root = m_scene->rootObject();
    if (root && side.facts.ok) {
        QMetaObject::invokeMethod(root, "setExtent", Q_ARG(QVariant, after),
                                  Q_ARG(QVariant, side.facts.minimum), Q_ARG(QVariant, side.facts.maximum));
    }
    updateSummary();
}

void ModelCompareView::onSideLoaded(bool after, bool ok, const QString &error, int bones, int animations)
{
    if (!ok)
        qCInfo(core::logUi).noquote() << "3D model could not be opened:" << error;
    Side &side = after ? m_after : m_before;
    if (ok)
        findUnityMaterials(after);
    side.bones = ok ? bones : 0;
    side.animations = ok ? animations : 0;
    if (QQuickItem *root = m_scene->rootObject()) {
        root->setProperty(after ? "afterMessage" : "beforeMessage",
                          ok ? QString() : core::L(QStringLiteral("modelCompare.cantOpen")));
    }
    // The scene's import is over; measuring the same file now cannot overlap it. Deferred to the
    // event loop so the scene gets to draw what it loaded first.
    const QString file = (after ? m_after : m_before).file;
    QTimer::singleShot(0, this, [this, after, file] {
        if ((after ? m_after : m_before).file == file)
            measure(after);
    });
}

void ModelCompareView::updateSummary()
{
    // What a person optimising a model wants to see at a glance: how many triangles, vertices and
    // parts each side has, and by how much that moved. Fewer reads in the "added" colour, more in
    // the "changed" one, with the words carrying it too (docs/07: never colour alone).
    const bool before = m_before.exists && m_before.measured && m_before.facts.ok;
    const bool after = m_after.exists && m_after.measured && m_after.facts.ok;
    if (!before && !after) {
        m_summary->clear();
        return;
    }
    const auto stat = [before, after, this](const QString &labelKey, qint64 ModelFacts::*field) {
        const QString label = core::L(QStringLiteral("modelCompare.stat.") + labelKey).toHtmlEscaped();
        if (!(before && after)) {
            const qint64 value = (after ? m_after.facts : m_before.facts).*field;
            return core::L(QStringLiteral("modelCompare.stat.same"),
                           {{QStringLiteral("label"), label}, {QStringLiteral("value"), QStringLiteral("<b>%1</b>").arg(grouped(value))}});
        }
        const qint64 was = m_before.facts.*field;
        const qint64 now = m_after.facts.*field;
        if (was == now) {
            return core::L(QStringLiteral("modelCompare.stat.same"),
                           {{QStringLiteral("label"), label}, {QStringLiteral("value"), QStringLiteral("<b>%1</b>").arg(grouped(now))}});
        }
        QString text = core::L(QStringLiteral("modelCompare.stat.changed"),
                               {{QStringLiteral("label"), label}, {QStringLiteral("before"), grouped(was)},
                                {QStringLiteral("after"), QStringLiteral("<b>%1</b>").arg(grouped(now))}});
        if (was > 0) {
            const double percent = (double(now) - double(was)) * 100.0 / double(was);
            const QString change = (percent > 0 ? QStringLiteral("+") : QString()) + QLocale().toString(percent, 'f', 0)
                + QLocale().percent();
            const QColor color = themeColor(now < was ? QStringLiteral("color.state.added") : QStringLiteral("color.state.modified"));
            text += QStringLiteral(" <span style=\"color:%1\">%2</span>")
                        .arg(color.name(), core::L(QStringLiteral("modelCompare.stat.change"), {{QStringLiteral("change"), change}}));
        }
        return text;
    };

    QStringList parts;
    parts << stat(QStringLiteral("triangles"), &ModelFacts::triangles);
    parts << stat(QStringLiteral("vertices"), &ModelFacts::vertices);
    parts << stat(QStringLiteral("parts"), &ModelFacts::parts);
    // Bones and animations only for models that have them, as the scene counted them.
    const auto counted = [&](const QString &labelKey, int Side::*field) {
        const int was = m_before.*field;
        const int now = m_after.*field;
        if ((before ? was : 0) == 0 && (after ? now : 0) == 0)
            return;
        const QString label = core::L(QStringLiteral("modelCompare.stat.") + labelKey).toHtmlEscaped();
        if (before && after && was != now) {
            parts << core::L(QStringLiteral("modelCompare.stat.changed"),
                             {{QStringLiteral("label"), label}, {QStringLiteral("before"), grouped(was)},
                              {QStringLiteral("after"), QStringLiteral("<b>%1</b>").arg(grouped(now))}});
        } else {
            parts << core::L(QStringLiteral("modelCompare.stat.same"),
                             {{QStringLiteral("label"), label}, {QStringLiteral("value"), QStringLiteral("<b>%1</b>").arg(grouped(after ? now : was))}});
        }
    };
    counted(QStringLiteral("bones"), &Side::bones);
    counted(QStringLiteral("animations"), &Side::animations);
    const QString size = core::L(QStringLiteral("modelCompare.stat.size")).toHtmlEscaped();
    if (before && after && dimensions(m_before.facts) != dimensions(m_after.facts)) {
        parts << core::L(QStringLiteral("modelCompare.stat.changed"),
                         {{QStringLiteral("label"), size}, {QStringLiteral("before"), dimensions(m_before.facts)},
                          {QStringLiteral("after"), QStringLiteral("<b>%1</b>").arg(dimensions(m_after.facts))}});
    } else {
        parts << core::L(QStringLiteral("modelCompare.stat.same"),
                         {{QStringLiteral("label"), size}, {QStringLiteral("value"), dimensions(after ? m_after.facts : m_before.facts)}});
    }
    m_summary->setText(parts.join(QStringLiteral(" &nbsp;&middot;&nbsp; ")));
}

void ModelCompareView::updateAnimationBar()
{
    QQuickItem *root = m_scene->rootObject();
    if (!root)
        return;
    const QStringList names = root->property("animationNames").toStringList();
    if (names != m_knownAnimations) {
        // A model with other animations: the one chosen last if it has it, else its first, playing
        // as last time, so a moving model is seen moving; or the rest pose, if that was chosen.
        m_knownAnimations = names;
        const QString wanted = names.isEmpty() || s_restPose ? QString()
                             : names.contains(s_chosenAnimation) ? s_chosenAnimation : names.first();
        if (root->property("animationName").toString() != wanted) {
            // Playing first: the change of animation calls this again, which reads it back.
            root->setProperty("playing", s_playing);
            root->setProperty("animationName", wanted);
            return;
        }
    }
    const QString current = root->property("animationName").toString();
    if (!current.isEmpty())
        s_playing = root->property("playing").toBool();

    const int bones = root->property("boneCount").toInt();
    m_animationBar->setVisible(!names.isEmpty() || bones > 0);
    m_bones->setVisible(bones > 0);
    const bool animated = !current.isEmpty();
    const bool playing = animated && root->property("playing").toBool();
    m_play->setVisible(!names.isEmpty());
    m_play->setEnabled(animated);
    m_play->setIcon(themeIcon(playing ? QStringLiteral("pause") : QStringLiteral("play")));
    m_play->setText(core::L(playing ? QStringLiteral("modelCompare.pause") : QStringLiteral("modelCompare.play")));
    m_animationButton->setVisible(!names.isEmpty());
    m_animationButton->setText(animated ? current : core::L(QStringLiteral("modelCompare.restPose")));

    m_animationMenu->clear();
    const auto addChoice = [this, &current](const QString &text, const QString &name) {
        QAction *action = m_animationMenu->addAction(text);
        action->setCheckable(true);
        action->setChecked(name == current);
        connect(action, &QAction::triggered, this, [this, name] { chooseAnimation(name); });
    };
    addChoice(core::L(QStringLiteral("modelCompare.restPose")), QString());
    m_animationMenu->addSeparator();
    for (const QString &name : names)
        addChoice(name, name);

    m_animationPosition->setVisible(animated);
    m_animationTime->setVisible(animated);
    updateAnimationTime();
}

void ModelCompareView::updateAnimationTime()
{
    QQuickItem *root = m_scene->rootObject();
    if (!root)
        return;
    const qreal length = root->property("animationLength").toReal();
    const qreal time = root->property("animationTime").toReal();
    {
        const QSignalBlocker blocker(m_animationPosition);
        m_animationPosition->setRange(0, int(length));
        m_animationPosition->setValue(int(time));
    }
    m_animationTime->setText(clock(time) + QStringLiteral(" / ") + clock(length));
}

void ModelCompareView::togglePlaying()
{
    if (QQuickItem *root = m_scene->rootObject())
        root->setProperty("playing", !root->property("playing").toBool());
}

void ModelCompareView::chooseAnimation(const QString &name)
{
    QQuickItem *root = m_scene->rootObject();
    if (!root)
        return;
    // Remembered for the next model, so it doesn't start moving again after the rest pose.
    s_restPose = name.isEmpty();
    if (!name.isEmpty())
        s_chosenAnimation = name;
    root->setProperty("animationTime", 0.0);
    if (!name.isEmpty())
        root->setProperty("playing", true);
    root->setProperty("animationName", name);
}

void ModelCompareView::applyTheme()
{
    QQuickItem *root = m_scene->rootObject();
    if (!root)
        return;
    root->setProperty("boneColor", themeColor(QStringLiteral("color.accent.text")));
    root->setProperty("backgroundColor", themeColor(QStringLiteral("color.bg.canvas")));
    root->setProperty("textColor", themeColor(QStringLiteral("color.text.primary")));
    root->setProperty("mutedColor", themeColor(QStringLiteral("color.text.muted")));
    root->setProperty("gap", themeSpace(QStringLiteral("md")));
    root->setProperty("margin", themeSpace(QStringLiteral("sm")));
    m_scene->setClearColor(themeColor(QStringLiteral("color.bg.canvas")));
}

qreal ModelCompareView::currentZoom() const
{
    const QQuickItem *root = m_scene->isVisible() || m_scene->status() == QQuickWidget::Ready ? m_scene->rootObject() : nullptr;
    return root ? root->property("zoom").toReal() : 0.0;
}

void ModelCompareView::setZoomControls(QWidget *controls)
{
    if (m_buttons->indexOf(controls) < 0)
        m_buttons->addWidget(controls);
}

void ModelCompareView::setZoom(qreal zoom)
{
    QQuickItem *root = m_scene->rootObject();
    if (!root)
        return;
    if (zoom <= 0)
        QMetaObject::invokeMethod(root, "fit");
    else
        QMetaObject::invokeMethod(root, "zoomBy", Q_ARG(QVariant, zoom / std::max(currentZoom(), 0.0001)));
}

} // namespace gitease::ui
