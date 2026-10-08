#include "ui/dialogs/LineUpDialog.h"

#include "core/history/TimelineLayout.h"
#include "core/i18n/Localization.h"
#include "ui/components/Inputs.h"
#include "ui/components/SettingsParts.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// The version's colour, as the picker and the timeline show it.
class ColorDot final : public QWidget {
public:
    ColorDot(const QColor &color, QWidget *parent)
        : QWidget(parent)
        , m_color(color)
    {
        setFixedSize(themeSpace(QStringLiteral("md")), themeSpace(QStringLiteral("md")));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(m_color);
        painter.drawEllipse(QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5));
    }

private:
    QColor m_color;
};

} // namespace

LineUpDialog::LineUpDialog(const QList<core::VersionInfo> &versions, const QString &currentVersion, const QStringList &ticked,
                           bool online, QWidget *parent)
    : QDialog(parent)
    , m_current(currentVersion)
    , m_online(online)
    , m_summary(mutedLabel(QString(), QStringLiteral("sm"), this))
    , m_buttons(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this))
{
    setWindowTitle(core::L(QStringLiteral("lineUp.window")));
    auto *intro = new QLabel(core::L(QStringLiteral("lineUp.intro"), {{QStringLiteral("version"), currentVersion}}), this);
    intro->setWordWrap(true);

    QStringList names;
    for (const core::VersionInfo &version : versions)
        names.append(version.name);
    if (!names.contains(currentVersion))
        names.prepend(currentVersion);
    const QHash<QString, int> colors = core::versionColors(names);

    // The current version first: everything comes to it.
    QList<core::VersionInfo> ordered;
    for (const core::VersionInfo &version : versions) {
        if (version.name == currentVersion)
            ordered.prepend(version);
        else
            ordered.append(version);
    }
    if (ordered.isEmpty() || ordered.first().name != currentVersion) {
        core::VersionInfo current;
        current.name = currentVersion;
        ordered.prepend(current);
    }

    auto *card = new SettingsCard;
    auto *rows = new QVBoxLayout(card);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(0);
    for (const core::VersionInfo &version : std::as_const(ordered)) {
        const bool isCurrent = version.name == currentVersion;
        QString hint;
        if (isCurrent)
            hint = core::L(QStringLiteral("lineUp.currentHint"));
        else if (version.onlyOnline)
            hint = core::L(QStringLiteral("lineUp.onlyOnlineHint"));
        else if (version.notInCurrent > 0)
            hint = core::Ln(QStringLiteral("lineUp.notInCurrentHint"), version.notInCurrent,
                            {{QStringLiteral("count"), version.notInCurrent}, {QStringLiteral("version"), currentVersion}});
        else
            hint = core::L(QStringLiteral("lineUp.alreadyInHint"), {{QStringLiteral("version"), currentVersion}});
        auto *toggle = new Switch;
        toggle->setChecked(isCurrent || ticked.contains(version.name));
        toggle->setEnabled(!isCurrent);
        QWidget *row = makeSettingsRow(card, version.name, hint, toggle);
        if (auto *layout = qobject_cast<QHBoxLayout *>(row->layout()))
            layout->insertWidget(0, new ColorDot(TimelineDelegate::laneColor(colors.value(version.name)), row), 0, Qt::AlignVCenter);
        rows->addWidget(row);
        m_switches.emplaceBack(version.name, toggle);
        connect(toggle, &QAbstractButton::toggled, this, &LineUpDialog::updateSummary);
    }

    // The card keeps its own height; the room under it stays empty.
    auto *holder = new QWidget;
    auto *holderLayout = new QVBoxLayout(holder);
    holderLayout->setContentsMargins(0, 0, 0, 0);
    holderLayout->addWidget(card);
    holderLayout->addStretch(1);
    auto *scroll = new QScrollArea(this);
    scroll->setWidget(holder);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
    layout->addWidget(intro);
    layout->addWidget(scroll, 1);
    layout->addWidget(m_summary);
    layout->addWidget(m_buttons);
    resize(520, 420);
    updateSummary();
}

QStringList LineUpDialog::chosen() const
{
    QStringList names;
    for (const auto &[name, toggle] : m_switches) {
        if (toggle->isChecked())
            names.append(name);
    }
    return names;
}

void LineUpDialog::updateSummary()
{
    const qsizetype count = chosen().size();
    QString summary = core::L(QStringLiteral("lineUp.howItWorks"));
    summary += QLatin1Char(' ');
    summary += m_online ? core::L(QStringLiteral("lineUp.thenUploaded")) : core::L(QStringLiteral("lineUp.stayHere"));
    m_summary->setText(summary);
    QPushButton *ok = m_buttons->button(QDialogButtonBox::Ok);
    ok->setText(core::Ln(QStringLiteral("lineUp.button"), int(count), {{QStringLiteral("count"), count}}));
    ok->setEnabled(count > 1);
}

} // namespace gitease::ui
