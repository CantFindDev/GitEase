#include "ui/components/ZoomControls.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/Paint.h"
#include "ui/shell/Shortcuts.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QHBoxLayout>
#include <QLocale>
#include <QMenu>
#include <QTimer>
#include <QToolButton>

namespace gitease::ui {
namespace {

/// How often, at most, the percent readout changes while the zoom moves.
constexpr int kReadoutIntervalMs = 100;

} // namespace

ZoomControls::ZoomControls(const QString &inShortcut, const QString &outShortcut, const QString &fitShortcut, QWidget *parent)
    : QWidget(parent)
    , m_in(new IconButton(QStringLiteral("zoom-in"), Shortcuts::tip(core::L(QStringLiteral("zoom.in")), inShortcut), this))
    , m_out(new IconButton(QStringLiteral("zoom-out"), Shortcuts::tip(core::L(QStringLiteral("zoom.out")), outShortcut), this))
    , m_fit(new IconButton(QStringLiteral("fit"), Shortcuts::tip(core::L(QStringLiteral("zoom.fit")), fitShortcut), this))
    , m_readout(new QToolButton(this))
    , m_settle(new QTimer(this))
{
    m_settle->setSingleShot(true);
    m_settle->setInterval(kReadoutIntervalMs);
    connect(m_settle, &QTimer::timeout, this, [this] {
        m_readout->setText(m_shownZoom > 0 ? QLocale().toString(qRound(m_shownZoom * 100)) + QStringLiteral(" %") : QString());
    });
    m_fit->setCheckable(true);
    m_readout->setAutoRaise(true);
    m_readout->setFont(themeFont(QStringLiteral("sm")));
    m_readout->setIcon(themeIcon(QStringLiteral("search"), QStringLiteral("color.text.muted")));
    m_readout->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    const int widest = fittingWidth(m_readout->font(), QLocale().toString(8888) + QStringLiteral(" %"));
    m_readout->setFixedWidth(widest + Theme::instance().size(QStringLiteral("icon.sm"), 16) + 3 * themeSpace(QStringLiteral("sm")));
    m_readout->setToolTip(core::L(QStringLiteral("zoom.readoutHint")));
    m_readout->setAccessibleName(core::L(QStringLiteral("zoom.readoutHint")));
    auto *menu = new QMenu(m_readout);
    menu->addAction(core::L(QStringLiteral("zoom.fit")), this, &ZoomControls::fitRequested);
    menu->addAction(core::L(QStringLiteral("zoom.size100")), this, [this] { emit zoomToRequested(1.0); });
    menu->addAction(core::L(QStringLiteral("zoom.size200")), this, [this] { emit zoomToRequested(2.0); });
    connect(m_readout, &QToolButton::clicked, this, [this, menu] { menu->popup(m_readout->mapToGlobal(QPoint(0, m_readout->height()))); });
    connect(m_in, &QToolButton::clicked, this, &ZoomControls::zoomInRequested);
    connect(m_out, &QToolButton::clicked, this, &ZoomControls::zoomOutRequested);
    connect(m_fit, &QToolButton::clicked, this, [this] {
        m_fit->setChecked(true);
        emit fitRequested();
    });

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("xs")));
    layout->addWidget(m_in);
    layout->addWidget(m_out);
    layout->addWidget(m_fit);
    layout->addWidget(m_readout);
}

void ZoomControls::setZoom(qreal zoom, bool fitting)
{
    if (m_fit->isChecked() != fitting)
        m_fit->setChecked(fitting);
    if (qRound(zoom * 100) == qRound(m_shownZoom * 100))
        return;
    m_shownZoom = zoom;
    if (!m_settle->isActive())
        m_settle->start();
}

} // namespace gitease::ui
