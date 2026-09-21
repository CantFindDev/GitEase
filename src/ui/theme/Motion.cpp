#include "ui/theme/Motion.h"

#include "ui/theme/Theme.h"

namespace gitease::ui::Motion {
namespace {

bool &enabledFlag()
{
    static bool enabled = true;
    return enabled;
}

} // namespace

void setEnabled(bool enabled)
{
    enabledFlag() = enabled;
}

bool enabled()
{
    return enabledFlag();
}

int duration(const QString &token)
{
    if (!enabledFlag())
        return 0;
    return Theme::instance().number(QStringLiteral("motion.") + token, 0);
}

} // namespace gitease::ui::Motion
