#include "ui/dialogs/SecretWarningDialog.h"

#include "core/fs/PathUtils.h"
#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/theme/Mascot.h"
#include "ui/theme/Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

// At most this many findings are named one by one; the rest are counted.
constexpr int kNamedFindings = 8;

// "• config/app.json, line 3: an Amazon Web Services key (AKIA••••)", one line a finding.
QString findingLines(const QList<core::SecretFinding> &findings)
{
    QStringList lines;
    for (const core::SecretFinding &finding : findings) {
        if (lines.size() == kNamedFindings) {
            lines.append(core::Ln(QStringLiteral("secrets.countMore"), int(findings.size() - kNamedFindings)));
            break;
        }
        const QVariantMap values{{QStringLiteral("file"), core::PathUtils::displayPath(finding.path)},
                                 {QStringLiteral("line"), finding.line},
                                 {QStringLiteral("what"), core::L(QStringLiteral("secrets.kind.") + finding.kind)},
                                 {QStringLiteral("hint"), finding.hint}};
        QString key = QStringLiteral("secrets.findingByName");
        if (finding.line > 0)
            key = finding.hint.isEmpty() ? QStringLiteral("secrets.findingOnLine") : QStringLiteral("secrets.findingOnLineHint");
        lines.append(core::L(key, values));
    }
    return lines.join(QLatin1Char('\n'));
}

// A wrapped label for one paragraph of the warning.
QLabel *paragraph(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    return label;
}

} // namespace

SecretWarningDialog::SecretWarningDialog(const QList<core::SecretFinding> &findings, bool othersLeft, QWidget *parent)
    : QDialog(parent)
{
    const int files = int(core::SecretScan::pathsOf(findings).size());
    setWindowTitle(core::L(QStringLiteral("secrets.windowTitle")));

    auto *face = new QLabel(this);
    face->setPixmap(themeMascot(MascotFace::Worried, QStringLiteral("md")));
    face->setAlignment(Qt::AlignTop);

    auto *heading = new QLabel(core::Ln(QStringLiteral("secrets.heading"), files), this);
    QFont headingFont = themeFont(QStringLiteral("title"));
    headingFont.setBold(true);
    heading->setFont(headingFont);
    heading->setWordWrap(true);

    auto *list = new QLabel(findingLines(findings), this);
    list->setTextInteractionFlags(Qt::TextSelectableByMouse);
    list->setWordWrap(true);

    auto *listBox = new QWidget(this);
    auto *listLayout = new QVBoxLayout(listBox);
    listLayout->setContentsMargins(themeSpace(QStringLiteral("sm")), themeSpace(QStringLiteral("xs")), 0,
                                   themeSpace(QStringLiteral("xs")));
    listLayout->addWidget(list);

    auto *danger = paragraph(core::L(QStringLiteral("secrets.whyDangerous")), this);
    auto *history = paragraph(core::L(QStringLiteral("secrets.staysInHistory")), this);
    auto *advice = paragraph(core::L(QStringLiteral("secrets.whatToDo")), this);
    auto *leaked = paragraph(core::L(QStringLiteral("secrets.ifAlreadyShared")), this);
    leaked->setForegroundRole(QPalette::PlaceholderText);

    auto *text = new QVBoxLayout;
    text->setSpacing(themeSpace(QStringLiteral("md")));
    text->addWidget(heading);
    text->addWidget(listBox);
    text->addWidget(danger);
    text->addWidget(history);
    text->addWidget(advice);
    text->addWidget(leaked);

    auto *top = new QHBoxLayout;
    top->setSpacing(themeSpace(QStringLiteral("lg")));
    top->addWidget(face, 0, Qt::AlignTop);
    top->addLayout(text, 1);

    auto *saveAnyway = new PillButton(core::L(QStringLiteral("secrets.saveAnyway")), PillButton::Variant::Danger, this);
    auto *goBack = new PillButton(core::L(QStringLiteral("secrets.goBack")), PillButton::Variant::Secondary, this);
    connect(saveAnyway, &QPushButton::clicked, this, [this] { m_choice = Choice::SaveAnyway; accept(); });
    connect(goBack, &QPushButton::clicked, this, &QDialog::reject);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(themeSpace(QStringLiteral("md")));
    buttons->addWidget(saveAnyway);
    buttons->addStretch();
    buttons->addWidget(goBack);
    if (othersLeft) {
        auto *leaveOut = new PillButton(core::Ln(QStringLiteral("secrets.saveWithout"), files), PillButton::Variant::Primary, this);
        leaveOut->setDefault(true);
        connect(leaveOut, &QPushButton::clicked, this, [this] { m_choice = Choice::LeaveOut; accept(); });
        buttons->addWidget(leaveOut);
    } else {
        goBack->setVariant(PillButton::Variant::Primary);
        goBack->setDefault(true);
    }

    auto *layout = new QVBoxLayout(this);
    const int pad = themeSpace(QStringLiteral("xl"));
    layout->setContentsMargins(pad, pad, pad, pad);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
    layout->addLayout(top);
    layout->addStretch();
    layout->addSpacing(themeSpace(QStringLiteral("sm")));
    layout->addLayout(buttons);
    setMinimumWidth(620);
}

SecretWarningDialog::Choice SecretWarningDialog::ask(const QList<core::SecretFinding> &findings, bool othersLeft, QWidget *parent)
{
    if (findings.isEmpty())
        return Choice::SaveAnyway;
    SecretWarningDialog dialog(findings, othersLeft, parent);
    dialog.exec();
    return dialog.m_choice;
}

} // namespace gitease::ui
