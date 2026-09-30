#include "ui/dialogs/BringBackDialog.h"

#include "core/fs/PathUtils.h"
#include "core/i18n/Localization.h"
#include "core/service/IGitBackend.h"
#include "ui/OperationFeedback.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/theme/Theme.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QScrollArea>
#include <QVBoxLayout>

#include <memory>

namespace gitease::ui {
namespace {

enum Option { KeepMine, UseKept, KeepBoth };

core::ClashChoice choiceFor(int option)
{
    switch (option) {
    case UseKept:
        return core::ClashChoice::UseKept;
    case KeepBoth:
        return core::ClashChoice::KeepBoth;
    default:
        return core::ClashChoice::KeepMine;
    }
}

} // namespace

BringBackDialog::BringBackDialog(const QStringList &clashes, const QList<core::FileChange> &files, QWidget *parent)
    : QDialog(parent)
    , m_summary(new QLabel(this))
{
    setWindowTitle(core::L(QStringLiteral("bringBack.windowTitle")));
    for (const core::FileChange &file : files) {
        if (file.kind == core::ChangeKind::Deleted)
            m_deleted.insert(file.path);
    }

    auto *heading = new QLabel(core::L(QStringLiteral("bringBack.clashHeading")), this);
    QFont headingFont = themeFont(QStringLiteral("title"));
    headingFont.setBold(true);
    heading->setFont(headingFont);
    heading->setWordWrap(true);

    auto *intro = new QLabel(core::L(QStringLiteral("bringBack.clashIntro")), this);
    intro->setWordWrap(true);

    auto *rows = new QWidget(this);
    auto *grid = new QGridLayout(rows);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(themeSpace(QStringLiteral("lg")));
    grid->setVerticalSpacing(themeSpace(QStringLiteral("sm")));
    grid->setColumnStretch(0, 1);
    int row = 0;
    const auto addRow = [&](const QString &label, const QString &tooltip) {
        auto *name = new QLabel(label, rows);
        name->setToolTip(tooltip);
        auto *toggle = new SegmentedToggle(rows);
        toggle->addOption(QStringLiteral("account"), core::L(QStringLiteral("bringBack.keepMine")));
        toggle->addOption(QStringLiteral("bring-back"), core::L(QStringLiteral("bringBack.useKept")));
        toggle->addOption(QStringLiteral("copy"), core::L(QStringLiteral("bringBack.keepBoth")));
        toggle->setAccessibleName(label);
        grid->addWidget(name, row, 0);
        grid->addWidget(toggle, row, 1);
        ++row;
        return toggle;
    };
    if (clashes.size() > 1) {
        SegmentedToggle *all = addRow(core::L(QStringLiteral("bringBack.allFiles")), {});
        connect(all, &SegmentedToggle::currentIndexChanged, this, [this](int option) {
            for (SegmentedToggle *toggle : std::as_const(m_toggles))
                toggle->setCurrentIndex(option);
        });
    }
    for (const QString &path : clashes) {
        SegmentedToggle *toggle = addRow(core::PathUtils::displayPath(path), path);
        m_toggles.insert(path, toggle);
        connect(toggle, &SegmentedToggle::currentIndexChanged, this, &BringBackDialog::updateSummary);
    }

    auto *scroll = new QScrollArea(this);
    scroll->setWidget(rows);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setMaximumHeight(rows->sizeHint().height() + 2 * themeSpace(QStringLiteral("sm")) + 240);

    m_summary->setWordWrap(true);
    m_summary->setStyleSheet(QStringLiteral("color: %1;").arg(themeColor(QStringLiteral("color.text.muted")).name()));

    auto *cancel = new PillButton(core::L(QStringLiteral("bringBack.cancel")), PillButton::Variant::Secondary, this);
    auto *confirm = new PillButton(core::L(QStringLiteral("bringBack.confirm")), PillButton::Variant::Primary, this);
    confirm->setIconName(QStringLiteral("bring-back"));
    confirm->setDefault(true);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(confirm, &QPushButton::clicked, this, &QDialog::accept);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(themeSpace(QStringLiteral("md")));
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(confirm);

    auto *layout = new QVBoxLayout(this);
    const int pad = themeSpace(QStringLiteral("xl"));
    layout->setContentsMargins(pad, pad, pad, pad);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
    layout->addWidget(heading);
    layout->addWidget(intro);
    layout->addWidget(scroll, 1);
    layout->addWidget(m_summary);
    layout->addLayout(buttons);
    setMinimumWidth(640);
    updateSummary();
}

void BringBackDialog::bringBack(QWidget *parent, core::IGitBackend &backend, const core::PutAsideEntry &entry,
                                const QStringList &paths, UndoPresenter undo)
{
    auto files = std::make_shared<QList<core::FileChange>>();
    auto clashes = std::make_shared<QStringList>();
    core::IGitBackend *service = &backend;
    QPointer<QWidget> owner(parent);
    whenSucceeded(parent,
                  backend.checkBringBack(entry, [files, clashes](const QList<core::FileChange> &found, const QStringList &clashing) {
                      *files = found;
                      *clashes = clashing;
                  }),
                  [owner, service, entry, paths, undo, files, clashes] {
                      if (!owner)
                          return;
                      core::BringBackRequest request{paths, {}};
                      QStringList asked;
                      for (const QString &path : std::as_const(*clashes)) {
                          if (paths.isEmpty() || paths.contains(path))
                              asked.append(path);
                      }
                      if (!asked.isEmpty()) {
                          BringBackDialog dialog(asked, *files, owner);
                          if (dialog.exec() != QDialog::Accepted || !owner)
                              return;
                          request.choices = dialog.choices();
                      }
                      auto result = std::make_shared<core::BringBackResult>();
                      const auto keep = [result](const core::BringBackResult &done) { *result = done; };
                      whenSucceeded(owner, service->bringBack(entry, request, keep), [owner, service, undo, result] {
                          if (!undo || !owner || result->waitingForDecisions || result->contents.isEmpty())
                              return;
                          QPointer<QWidget> parentForUndo = owner;
                          undo(describe(*result), [parentForUndo, service, result] {
                              if (parentForUndo)
                                  whenSucceeded(parentForUndo, service->undoBringBack(*result), [] {});
                          });
                      });
                  });
}

QString BringBackDialog::describe(const core::BringBackResult &result)
{
    const int count = int(result.broughtBack.size() + result.copies.size());
    QStringList sentences;
    if (count == 1) {
        const QString file = result.broughtBack.isEmpty() ? result.copies.first() : result.broughtBack.first();
        sentences.append(core::L(QStringLiteral("bringBack.doneFile"),
                                 {{QStringLiteral("file"), core::PathUtils::displayPath(file)}}));
    } else {
        sentences.append(core::L(QStringLiteral("bringBack.doneFiles"), {{QStringLiteral("count"), count}}));
    }
    if (!result.copies.isEmpty() && count > 1)
        sentences.append(core::Ln(QStringLiteral("bringBack.doneCopies"), int(result.copies.size())));
    if (!result.replaced.isEmpty())
        sentences.append(core::Ln(QStringLiteral("bringBack.doneReplaced"), int(result.replaced.size())));
    if (result.left > 0)
        sentences.append(core::Ln(QStringLiteral("bringBack.doneLeft"), result.left));
    return sentences.join(QLatin1Char(' '));
}

QHash<QString, core::ClashChoice> BringBackDialog::choices() const
{
    QHash<QString, core::ClashChoice> result;
    for (auto it = m_toggles.cbegin(); it != m_toggles.cend(); ++it)
        result.insert(it.key(), choiceFor(it.value()->currentIndex()));
    return result;
}

void BringBackDialog::updateSummary()
{
    int kept = 0;
    int replaced = 0;
    int copied = 0;
    for (auto it = m_toggles.cbegin(); it != m_toggles.cend(); ++it) {
        const int option = it.value()->currentIndex();
        if (option == UseKept)
            ++replaced;
        else if (option == KeepBoth && !m_deleted.contains(it.key()))
            ++copied;
        else
            ++kept;
    }
    QStringList lines;
    if (replaced > 0)
        lines.append(core::Ln(QStringLiteral("bringBack.summaryReplaced"), replaced));
    if (copied > 0)
        lines.append(core::Ln(QStringLiteral("bringBack.summaryCopied"), copied,
                              {{QStringLiteral("label"), core::L(QStringLiteral("bringBack.copyLabel"))}}));
    if (kept > 0)
        lines.append(core::Ln(QStringLiteral("bringBack.summaryKept"), kept));
    m_summary->setText(lines.join(QLatin1Char(' ')));
}

} // namespace gitease::ui
