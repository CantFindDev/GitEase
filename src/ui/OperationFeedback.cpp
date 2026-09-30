#include "ui/OperationFeedback.h"

#include "core/i18n/Localization.h"

#include "core/service/GitOperation.h"
#include "ui/dialogs/ErrorDialog.h"

#include <QMetaObject>
#include <QPointer>
#include <QWidget>

namespace gitease::ui {

void onFinished(QObject *context, core::GitOperation *operation, std::function<void()> onSuccess,
                std::function<void(const core::UserFacingError &)> onFailure)
{
    QObject::connect(operation, &core::GitOperation::finished, context,
                     [context, operation, onSuccess = std::move(onSuccess), onFailure = std::move(onFailure)] {
        // Copy the outcome now; the operation is deleted soon after this signal.
        const bool succeeded = operation->state() == core::GitOperation::State::Succeeded;
        const core::UserFacingError error = operation->error();
        QMetaObject::invokeMethod(context, [succeeded, error, onSuccess, onFailure] {
            if (succeeded) {
                if (onSuccess)
                    onSuccess();
            } else if (onFailure) {
                onFailure(error);
            }
        }, Qt::QueuedConnection);
    });
}

void whenSucceeded(QWidget *dialogParent, core::GitOperation *operation, std::function<void()> onSuccess)
{
    QPointer<QWidget> parent(dialogParent);
    onFinished(dialogParent, operation, std::move(onSuccess), [parent](const core::UserFacingError &error) {
        if (error.isError() && parent)
            ErrorDialog::showError(error, parent);
    });
}

QString stageText(const QString &stage, int count, int percent)
{
    if (stage.isEmpty())
        return {};
    QString text = stage == QLatin1StringView("getting") && count > 0
        ? core::Ln(QStringLiteral("sync.stage.gettingCount"), count)
        : core::L(QStringLiteral("sync.stage.%1").arg(stage));
    if (percent >= 0)
        text = core::L(QStringLiteral("sync.stage.withPercent"), {{QStringLiteral("stage"), text}, {QStringLiteral("percent"), percent}});
    return text;
}

} // namespace gitease::ui
