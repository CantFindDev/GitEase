#include "ui/widgets/ModelCompareView.h"
#include "core/i18n/Localization.h"
#include "core/log/Log.h"
#include "core/preview/UnityMaterial.h"
#include "ui/components/Inputs.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QColor>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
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
{
    // Material or No material slides; Light and Wireframe turn on and off beside it, in any mix. The
    // choices hold for every model shown until GitEase closes.
    static int chosenSurface = 0;
    static bool chosenLight = true;
    static bool chosenWireframe = false;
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
        connect(root, SIGNAL(sideLoaded(bool, bool, QString)), this, SLOT(onSideLoaded(bool, bool, QString)));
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
    }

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
}

void ModelCompareView::showModels(const QString &beforeFile, const QString &afterFile, const QString &beforeTitle,
                                  const QString &afterTitle)
{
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
    // What the ball needs, with each texture found through its id; a texture that isn't in the
    // project (or isn't a picture Qt reads) is simply left off.
    const auto look = [&assets](const core::UnityMaterial &material) {
        const auto picture = [&assets](const core::UnityTexture &texture) -> QVariant {
            const QString file = assets.value(texture.guid);
            return !file.isEmpty() && QFileInfo::exists(file) ? QVariant(QUrl::fromLocalFile(file)) : QVariant();
        };
        const auto colour = [](const core::UnityColor &c) { return QColor::fromRgbF(float(c.r), float(c.g), float(c.b), float(c.a)); };
        QVariantMap map;
        map.insert(QStringLiteral("baseColor"), colour(material.baseColor));
        map.insert(QStringLiteral("baseMap"), picture(material.baseMap));
        map.insert(QStringLiteral("tiling"), QVector2D(float(material.baseMap.scale.x()), float(material.baseMap.scale.y())));
        map.insert(QStringLiteral("offset"), QVector2D(float(material.baseMap.offset.x()), float(material.baseMap.offset.y())));
        map.insert(QStringLiteral("normalMap"), picture(material.normalMap));
        map.insert(QStringLiteral("normalStrength"), material.normalStrength);
        map.insert(QStringLiteral("emission"), colour(material.emission));
        map.insert(QStringLiteral("emissionMap"), picture(material.emissionMap));
        map.insert(QStringLiteral("metalness"), material.metallic);
        map.insert(QStringLiteral("roughness"), 1.0 - material.smoothness);
        return map;
    };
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
}

void ModelCompareView::clear()
{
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

void ModelCompareView::onSideLoaded(bool after, bool ok, const QString &error)
{
    if (!ok)
        qCInfo(core::logUi).noquote() << "3D model could not be opened:" << error;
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

void ModelCompareView::applyTheme()
{
    QQuickItem *root = m_scene->rootObject();
    if (!root)
        return;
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
