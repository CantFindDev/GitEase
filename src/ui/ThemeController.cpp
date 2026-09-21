#include "ui/ThemeController.h"

#include "core/resources/ResourcePaths.h"
#include "ui/theme/Theme.h"

#include <QApplication>
#include <QDir>
#include <QFontDatabase>
#include <QPalette>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>

namespace gitease::ui {
namespace {

QPalette darkFusionPalette()
{
    QPalette p;
    const QColor window(0x2b, 0x2b, 0x2b);
    const QColor base(0x1e, 0x1e, 0x1e);
    const QColor text(0xe6, 0xe6, 0xe6);
    const QColor disabledText(0x80, 0x80, 0x80);
    const QColor highlight(0x3d, 0x7a, 0xd6);

    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, window);
    p.setColor(QPalette::ToolTipBase, window);
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::PlaceholderText, disabledText);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, window);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::BrightText, Qt::white);
    p.setColor(QPalette::Link, highlight.lighter(130));
    p.setColor(QPalette::Highlight, highlight);
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::Light, window.lighter(150));
    p.setColor(QPalette::Midlight, window.lighter(125));
    p.setColor(QPalette::Mid, window.darker(125));
    p.setColor(QPalette::Dark, window.darker(150));
    p.setColor(QPalette::Shadow, Qt::black);
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, disabledText);
    return p;
}

Qt::ColorScheme toColorScheme(app::ThemeMode mode)
{
    switch (mode) {
    case app::ThemeMode::Light:
        return Qt::ColorScheme::Light;
    case app::ThemeMode::Dark:
        return Qt::ColorScheme::Dark;
    case app::ThemeMode::System:
        break;
    }
    return Qt::ColorScheme::Unknown; // Unknown = follow the operating system
}

} // namespace

ThemeController::ThemeController(const QString &preferredStyle, QObject *parent)
    : QObject(parent)
{
    if (!preferredStyle.isEmpty() && QStyleFactory::keys().contains(preferredStyle, Qt::CaseInsensitive))
        QApplication::setStyle(preferredStyle);
    m_nativeStyleName = QApplication::style()->name();
    installFonts();

    // Editing the type scale in a debug build has to move the whole window, not only the labels
    // that ask for a token themselves.
    connect(&Theme::instance(), &Theme::changed, this, [] {
        QApplication::setFont(Theme::instance().font(QStringLiteral("md")));
    });
}

void ThemeController::installFonts()
{
    // Measured before anything is changed: this is the size the person's system asks for, and the
    // type scale is drawn against 9 points, so a bigger system font enlarges the whole scale.
    const double systemSize = QApplication::font().pointSizeF();
    const double base = Theme::instance().number(QStringLiteral("type.baseSystemSize"), 9);
    if (systemSize > 0.0 && base > 0.0)
        Theme::instance().setSystemFontScale(systemSize / base);

    const QString folder = core::ResourcePaths::file(QStringLiteral("fonts"));
    if (folder.isEmpty())
        return; // no bundled fonts in this build: the theme's later families are used instead
    const QDir dir(folder);
    const QStringList files = dir.entryList({QStringLiteral("*.ttf"), QStringLiteral("*.otf")}, QDir::Files);
    for (const QString &name : files)
        QFontDatabase::addApplicationFont(dir.filePath(name));
}

void ThemeController::apply(app::ThemeMode mode)
{
    m_mode = mode;
    const Qt::ColorScheme requested = toColorScheme(mode);

    useNativeStyle();
    QGuiApplication::styleHints()->setColorScheme(requested);

    // Some Linux desktops ignore the override; then paint the requested scheme ourselves.
    if (requested != Qt::ColorScheme::Unknown && QGuiApplication::styleHints()->colorScheme() != requested)
        useFusionFallback(requested == Qt::ColorScheme::Dark);

    // The colours GitEase draws with follow whichever scheme actually ended up in use, so they
    // match even when "Same as my computer" is what decided it.
    const bool dark = QGuiApplication::styleHints()->colorScheme() != Qt::ColorScheme::Light;
    Theme::instance().load(dark ? QStringLiteral("dark") : QStringLiteral("light"));

    // The whole window reads in the theme's own family and body size; every other size on screen is
    // a token above or below this one.
    QApplication::setFont(Theme::instance().font(QStringLiteral("md")));
}

void ThemeController::useNativeStyle()
{
    if (!m_usingFallback)
        return;
    m_usingFallback = false;
    QApplication::setStyle(m_nativeStyleName);
    QApplication::setPalette(QApplication::style()->standardPalette());
}

void ThemeController::useFusionFallback(bool dark)
{
    m_usingFallback = true;
    QApplication::setStyle(QStringLiteral("Fusion"));
    QApplication::setPalette(dark ? darkFusionPalette() : QApplication::style()->standardPalette());
}

} // namespace gitease::ui
