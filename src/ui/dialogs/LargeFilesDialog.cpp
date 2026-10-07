#include "ui/dialogs/LargeFilesDialog.h"
#include "core/i18n/Localization.h"
#include "ui/components/Inputs.h"
#include "ui/theme/Theme.h"

#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "ui/OperationFeedback.h"
#include "ui/dialogs/ErrorDialog.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace gitease::ui {

LargeFilesDialog::LargeFilesDialog(core::IGitBackend &backend, QWidget *parent)
    : QDialog(parent)
    , m_backend(backend)
    , m_intro(new QLabel(this))
    , m_problem(new QLabel(this))
    , m_summary(new QLabel(this))
    , m_save(new QPushButton(core::L(QStringLiteral("bigFilesDialog.saveSetup")), this))
    , m_close(new QPushButton(core::L(QStringLiteral("bigFilesDialog.close")), this))
{
    setWindowTitle(core::L(QStringLiteral("bigFilesDialog.bigFiles")));

    m_intro->setWordWrap(true);
    m_intro->setText(core::L(QStringLiteral("bigFilesDialog.photosVideosDScenesHugeProject")));

    auto *types = new QVBoxLayout;
    for (const core::LargeFileType &type : core::LargeFileTypes::all()) {
        auto *box = new Switch(type.name, this);
        box->setToolTip(type.patterns.join(QLatin1String("  ")));
        auto *examples = new QLabel(type.examples, this);
        examples->setForegroundRole(QPalette::PlaceholderText);
        examples->setWordWrap(true);
        examples->setContentsMargins(themeSpace(QStringLiteral("xl")), 0, 0,
                                     themeSpace(QStringLiteral("xs")));

        connect(box, &Switch::toggled, this, &LargeFilesDialog::updateSummary);
        m_boxes.insert(type.id, box);
        types->addWidget(box);
        types->addWidget(examples);
    }
    types->addStretch();

    auto *typesHolder = new QWidget(this);
    typesHolder->setLayout(types);
    auto *scroll = new QScrollArea(this);
    scroll->setWidget(typesHolder);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    m_summary->setWordWrap(true);
    m_problem->setWordWrap(true);
    m_problem->setStyleSheet(QStringLiteral("color: %1;")
                                 .arg(themeColor(QStringLiteral("color.problem")).name()));
    m_problem->hide();

    m_save->setDefault(true);
    connect(m_save, &QPushButton::clicked, this, &LargeFilesDialog::apply);
    connect(m_close, &QPushButton::clicked, this, &QDialog::reject);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(m_close);
    buttons->addWidget(m_save);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_intro);
    layout->addSpacing(8);
    layout->addWidget(scroll, 1);
    layout->addWidget(m_summary);
    layout->addWidget(m_problem);
    layout->addLayout(buttons);
    resize(620, 560);

    load();
}

void LargeFilesDialog::load()
{
    setBusy(true);
    onFinished(this, m_backend.loadLargeFileSetup([this](const core::LargeFileSetup &setup) {
        m_available = setup.available;
        m_tracked = setup.trackedPatterns;
        for (const core::LargeFileType &type : core::LargeFileTypes::all()) {
            Switch *box = m_boxes.value(type.id);
            if (!box)
                continue;
            const QSignalBlocker blocker(box);
            box->setChecked(core::LargeFileTypes::stateOf(type, m_tracked) != core::TrackingState::Off);
        }
    }), [this] {
        setBusy(false);
        if (!m_available) {
            m_problem->setText(core::L(QStringLiteral("bigFilesDialog.gitLfsIsntInstalledComputerIts")));
            m_problem->show();
            m_save->setEnabled(false);
        }
        updateSummary();
    }, [this](const core::UserFacingError &error) {
        setBusy(false);
        m_problem->setText(error.title());
        m_problem->show();
        m_save->setEnabled(false);
    });
}

void LargeFilesDialog::updateSummary()
{
    QStringList turningOn;
    QStringList turningOff;
    for (const core::LargeFileType &type : core::LargeFileTypes::all()) {
        const Switch *box = m_boxes.value(type.id);
        if (!box)
            continue;
        // A type that is only partly set up (an older list, or one written by hand) still has
        // something to change, whichever way the tick goes.
        const core::TrackingState state = core::LargeFileTypes::stateOf(type, m_tracked);
        if (box->isChecked() && state != core::TrackingState::On)
            turningOn.append(type.name);
        else if (!box->isChecked() && state != core::TrackingState::Off)
            turningOff.append(type.name);
    }

    QStringList lines;
    if (!turningOn.isEmpty())
        lines.append(core::L(QStringLiteral("bigFilesDialog.nowTheseStoredAlongsideProjectKinds"), {{QStringLiteral("kinds"), turningOn.join(core::L(QStringLiteral("bigFilesDialog.text")))}}));
    if (!turningOff.isEmpty())
        lines.append(core::L(QStringLiteral("bigFilesDialog.theseGoBackBeingStoredNormal"), {{QStringLiteral("kinds"), turningOff.join(core::L(QStringLiteral("bigFilesDialog.text")))}}));
    if (lines.isEmpty()) {
        lines.append(m_tracked.isEmpty() ? core::L(QStringLiteral("bigFilesDialog.nothingStoredSeparatelyYet"))
                                         : core::L(QStringLiteral("bigFilesDialog.alreadySetUpTickUntickSomething")));
    } else {
        lines.append(core::L(QStringLiteral("bigFilesDialog.filesAlreadySavedStayWhereCounts")));
    }
    m_summary->setText(lines.join(QLatin1Char('\n')));
    m_save->setEnabled(!m_busy && m_available && (!turningOn.isEmpty() || !turningOff.isEmpty()));
}

void LargeFilesDialog::apply()
{
    QStringList add;
    QStringList remove;
    for (const core::LargeFileType &type : core::LargeFileTypes::all()) {
        const Switch *box = m_boxes.value(type.id);
        if (!box)
            continue;
        const bool wasOn = core::LargeFileTypes::stateOf(type, m_tracked) != core::TrackingState::Off;
        if (box->isChecked())
            add.append(type.patterns);
        else if (wasOn)
            remove.append(type.patterns);
    }

    setBusy(true);
    m_problem->hide();
    onFinished(this, m_backend.setLargeFileTypes(add, remove), [this] { accept(); },
               [this](const core::UserFacingError &error) {
                   setBusy(false);
                   updateSummary();
                   if (error.kind != core::UserFacingError::Kind::None)
                       ErrorDialog::showError(error, this);
               });
}

void LargeFilesDialog::setBusy(bool busy)
{
    m_busy = busy;
    m_save->setEnabled(!busy && m_available);
    m_close->setEnabled(!busy);
}

} // namespace gitease::ui
