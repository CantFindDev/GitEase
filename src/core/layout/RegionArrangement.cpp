#include "core/layout/RegionArrangement.h"

#include <QStringList>

#include <array>

namespace gitease::core {
namespace {

constexpr std::array<std::pair<RegionSlot, QLatin1StringView>, 4> kSlotNames{{
    {RegionSlot::Right, QLatin1StringView("right")},
    {RegionSlot::Bottom, QLatin1StringView("bottom")},
    {RegionSlot::Left, QLatin1StringView("left")},
    {RegionSlot::Top, QLatin1StringView("top")},
}};

} // namespace

bool isSideBySide(RegionSlot slot)
{
    return slot == RegionSlot::Right || slot == RegionSlot::Left;
}

bool movableComesFirst(RegionSlot slot)
{
    return slot == RegionSlot::Left || slot == RegionSlot::Top;
}

QString slotName(RegionSlot slot)
{
    for (const auto &[value, name] : kSlotNames) {
        if (value == slot)
            return QString(name);
    }
    return QStringLiteral("right");
}

QString writeArrangement(const RegionArrangement &arrangement)
{
    QStringList sizes;
    for (int size : arrangement.sizes)
        sizes.append(QString::number(size));
    return slotName(arrangement.slot) + QLatin1Char('|') + sizes.join(QLatin1Char(','));
}

RegionArrangement readArrangement(const QString &saved, RegionSlot fallback)
{
    RegionArrangement result;
    result.slot = fallback;
    const QStringList parts = saved.split(QLatin1Char('|'));
    if (parts.size() != 2)
        return result;
    bool known = false;
    for (const auto &[value, name] : kSlotNames) {
        if (parts.first() == name) {
            result.slot = value;
            known = true;
        }
    }
    if (!known)
        return {fallback, {}};
    if (parts.at(1).isEmpty())
        return result;
    const QStringList sizes = parts.at(1).split(QLatin1Char(','));
    if (sizes.size() != 2)
        return result;
    for (const QString &text : sizes) {
        bool ok = false;
        const int size = text.toInt(&ok);
        if (!ok || size <= 0) {
            result.sizes.clear();
            return result;
        }
        result.sizes.append(size);
    }
    return result;
}

} // namespace gitease::core
