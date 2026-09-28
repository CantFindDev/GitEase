#include "ui/widgets/ModelCompareView.h"
#include "core/i18n/Localization.h"
#include "core/log/Log.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMetaObject>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickWidget>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <limits>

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

// A count small enough for choosing between "1 triangle" and "2 triangles".
int countForPlural(qint64 count)
{
    return int(std::min<qint64>(count, std::numeric_limits<int>::max()));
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
    , m_fit(new QToolButton(this))
    , m_wireframe(new QToolButton(this))
{
    m_before.watcher = new QFutureWatcher<ModelFacts>(this);
    m_after.watcher = new QFutureWatcher<ModelFacts>(this);

    m_fit->setIcon(themeIcon(QStringLiteral("fit")));
    m_fit->setText(core::L(QStringLiteral("modelCompare.fit")));
    m_fit->setToolTip(core::L(QStringLiteral("modelCompare.fitHint")));
    m_wireframe->setIcon(themeIcon(QStringLiteral("wireframe")));
    m_wireframe->setText(core::L(QStringLiteral("modelCompare.wireframe")));
    m_wireframe->setToolTip(core::L(QStringLiteral("modelCompare.wireframeHint")));
    m_wireframe->setCheckable(true);
    for (QToolButton *button : {m_fit, m_wireframe}) {
        button->setAutoRaise(true);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    }
    m_summary->setForegroundRole(QPalette::PlaceholderText);
    m_summary->setWordWrap(true);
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
        m_fit->setEnabled(false);
        m_wireframe->setEnabled(false);
    } else {
        QQuickItem *root = m_scene->rootObject();
        connect(root, SIGNAL(sideLoaded(bool, bool, QString)), this, SLOT(onSideLoaded(bool, bool, QString)));
        connect(m_fit, &QToolButton::clicked, this, [root] { QMetaObject::invokeMethod(root, "fit"); });
        connect(m_wireframe, &QToolButton::toggled, this, [root](bool on) { root->setProperty("wireframe", on); });
    }

    for (bool after : {false, true}) {
        Side *side = after ? &m_after : &m_before;
        connect(side->watcher, &QFutureWatcher<ModelFacts>::finished, this, [this, side, after] {
            side->facts = side->watcher->result();
            side->measured = true;
            QQuickItem *root = m_scene->rootObject();
            if (root && side->facts.ok) {
                QMetaObject::invokeMethod(root, "setExtent", Q_ARG(QVariant, after),
                                          Q_ARG(QVariant, side->facts.minimum), Q_ARG(QVariant, side->facts.maximum));
            }
            updateSummary();
        });
    }

    auto *buttons = new QHBoxLayout;
    const int margin = themeSpace(QStringLiteral("md"));
    buttons->setContentsMargins(margin, themeSpace(QStringLiteral("xs")), margin, 0);
    buttons->setSpacing(themeSpace(QStringLiteral("xs")));
    buttons->addWidget(m_summary, 1);
    buttons->addWidget(m_wireframe);
    buttons->addWidget(m_fit);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("xs")));
    layout->addLayout(buttons);
    layout->addWidget(m_scene, 1);
    layout->addWidget(m_unavailable, 1);
}

void ModelCompareView::showModels(const QString &beforeFile, const QString &afterFile, const QString &beforeTitle,
                                  const QString &afterTitle)
{
    measure(m_before, beforeFile);
    measure(m_after, afterFile);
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
    root->setProperty("beforeSource", m_before.exists ? QUrl::fromLocalFile(beforeFile) : QUrl());
    root->setProperty("afterSource", m_after.exists ? QUrl::fromLocalFile(afterFile) : QUrl());
    QMetaObject::invokeMethod(root, "fit");
}

void ModelCompareView::clear()
{
    if (QQuickItem *root = m_scene->rootObject()) {
        root->setProperty("beforeSource", QUrl());
        root->setProperty("afterSource", QUrl());
    }
}

void ModelCompareView::measure(Side &side, const QString &file)
{
    side.exists = !file.isEmpty();
    side.measured = false;
    side.facts = {};
    // setFuture() drops the answer of a model that was superseded before it was measured.
    side.watcher->setFuture(side.exists ? QtConcurrent::run(measureModel, file) : QFuture<ModelFacts>());
}

void ModelCompareView::onSideLoaded(bool after, bool ok, const QString &error)
{
    if (!ok)
        qCInfo(core::logUi).noquote() << "3D model could not be opened:" << error;
    if (QQuickItem *root = m_scene->rootObject()) {
        root->setProperty(after ? "afterMessage" : "beforeMessage",
                          ok ? QString() : core::L(QStringLiteral("modelCompare.cantOpen")));
    }
}

void ModelCompareView::updateSummary()
{
    const bool before = m_before.exists && m_before.measured && m_before.facts.ok;
    const bool after = m_after.exists && m_after.measured && m_after.facts.ok;
    QStringList parts;
    if (before && after) {
        const QString was = dimensions(m_before.facts);
        const QString now = dimensions(m_after.facts);
        parts << (was == now ? core::L(QStringLiteral("modelCompare.sizeSame"), {{QStringLiteral("size"), now}})
                             : core::L(QStringLiteral("modelCompare.sizeWasNow"),
                                       {{QStringLiteral("before"), was}, {QStringLiteral("after"), now}}));
        parts << (m_before.facts.triangles == m_after.facts.triangles
                      ? core::Ln(QStringLiteral("modelCompare.trianglesSame"), countForPlural(m_after.facts.triangles),
                                 {{QStringLiteral("number"), grouped(m_after.facts.triangles)}})
                      : core::L(QStringLiteral("modelCompare.trianglesWasNow"),
                                {{QStringLiteral("before"), grouped(m_before.facts.triangles)},
                                 {QStringLiteral("after"), grouped(m_after.facts.triangles)}}));
    } else if (before || after) {
        const ModelFacts &facts = after ? m_after.facts : m_before.facts;
        parts << core::L(QStringLiteral("modelCompare.sizeOne"), {{QStringLiteral("size"), dimensions(facts)}});
        parts << core::Ln(QStringLiteral("modelCompare.trianglesSame"), countForPlural(facts.triangles),
                          {{QStringLiteral("number"), grouped(facts.triangles)}});
    }
    m_summary->setText(parts.join(QStringLiteral("   ·   ")));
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

} // namespace gitease::ui
