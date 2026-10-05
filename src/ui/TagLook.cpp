#include "ui/TagLook.h"

#include "core/i18n/Localization.h"
#include "ui/theme/Theme.h"

namespace gitease::ui::TagLook {

QString name(const core::SnapshotTag &tag)
{
    return tag.id;
}

QColor color(const core::SnapshotTag &tag)
{
    if (!tag.color.isEmpty())
        return resolve(tag.color);
    return themeColor(tag.colorToken.isEmpty() ? QStringLiteral("color.palette.grey") : tag.colorToken);
}

QString hint(const core::SnapshotTag &tag)
{
    const QString key = QStringLiteral("tags.") + tag.id + QStringLiteral("Hint");
    return core::Localization::instance().has(key) ? core::L(key) : QString();
}

QColor resolve(const QString &spec)
{
    if (spec.startsWith(QLatin1Char('#')))
        return QColor(spec);
    return themeColor(QStringLiteral("color.palette.") + (spec.isEmpty() ? QStringLiteral("grey") : spec));
}

QString paletteName(const QString &key)
{
    return core::L(QStringLiteral("tagEditor.palette.") + key);
}

} // namespace gitease::ui::TagLook
