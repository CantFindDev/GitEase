#include "ui/components/PageScale.h"

#include "ui/theme/Theme.h"

#include <algorithm>
#include <cmath>

namespace gitease::ui {
namespace {

constexpr double kMaxPageScale = 1.2;

} // namespace

double pageScale(const QSize &available, const QSize &designSize)
{
    if (designSize.isEmpty())
        return 1.0;
    const double across = double(available.width()) / designSize.width();
    const double down = double(available.height()) / designSize.height();
    return std::clamp(std::min(across, down), 1.0, kMaxPageScale);
}

QFont scaledFont(const QString &token, double scale, bool bold)
{
    QFont font = themeFont(token);
    font.setPointSizeF(font.pointSizeF() * scale);
    font.setBold(bold);
    return font;
}

int scaled(int pixels, double scale)
{
    return int(std::lround(pixels * scale));
}

} // namespace gitease::ui
