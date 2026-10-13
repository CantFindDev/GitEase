#include "ui/ThemeController.h"

#include "core/resources/ResourcePaths.h"
#include "ui/theme/StudioStyle.h"
#include "ui/theme/Theme.h"
#include "ui/theme/ThemeFiles.h"

#include <QApplication>
#include <QDir>
#include <QFontDatabase>
#include <QPalette>
#include <QStyle>
#include <QStyleHints>

namespace gitease::ui {
namespace {

// The whole application's palette, built from the theme's tokens, so every standard control
// (menus, dialogs, inputs, lists that paint nothing of their own) reads in the same colours as the
// panels GitEase paints itself.
QPalette tokenPalette()
{
    const Theme &theme = Theme::instance();
    const QColor window = theme.color(QStringLiteral("color.bg.base"));
    const QColor panel = theme.color(QStringLiteral("color.bg.panel"));
    const QColor raised = theme.color(QStringLiteral("color.bg.raised"));
    const QColor input = theme.color(QStringLiteral("color.bg.input"));
    const QColor text = theme.color(QStringLiteral("color.text.primary"));
    const QColor muted = theme.color(QStringLiteral("color.text.muted"));
    const QColor disabled = theme.color(QStringLiteral("color.text.disabled"));
    const QColor accent = theme.color(QStringLiteral("color.accent.base"));
    const QColor onAccent = theme.color(QStringLiteral("color.text.onAccent"));
    const QColor line = theme.color(QStringLiteral("color.line.subtle"));

    QPalette p;
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, input);
    p.setColor(QPalette::AlternateBase, panel);
    p.setColor(QPalette::ToolTipBase, raised);
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::PlaceholderText, muted);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, raised);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::BrightText, onAccent);
    p.setColor(QPalette::Link, theme.color(QStringLiteral("color.accent.text")));
    p.setColor(QPalette::LinkVisited, theme.color(QStringLiteral("color.accent.text")));
    // A selected row is the quiet selection fill with its text unchanged (docs/ui/02 §1), not a
    // block of accent: status words and thumbnails stay readable on it. The accent itself is kept
    // for the primary action.
    p.setColor(QPalette::Highlight, theme.color(QStringLiteral("color.bg.selected")));
    p.setColor(QPalette::HighlightedText, text);
    p.setColor(QPalette::Accent, accent);
    // Fusion draws frames and bevels from these; the subtle line keeps them quiet.
    p.setColor(QPalette::Light, theme.color(QStringLiteral("color.bg.hover")));
    p.setColor(QPalette::Midlight, raised);
    p.setColor(QPalette::Mid, line);
    p.setColor(QPalette::Dark, line);
    p.setColor(QPalette::Shadow, window.darker(160));
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::PlaceholderText})
        p.setColor(QPalette::Disabled, role, disabled);
    p.setColor(QPalette::Disabled, QPalette::Highlight, line);
    return p;
}

// The one piece of style sheet the application carries: thin overlay-style scrollbars, which have
// no semantic state and cannot be coloured through the palette alone (docs/ui/07 §5).
QString scrollBarCss()
{
    const QString thumb = Theme::instance().color(QStringLiteral("color.scroll.thumb")).name();
    return QStringLiteral(
               "QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }"
               "QScrollBar:horizontal { background: transparent; height: 10px; margin: 0; }"
               "QScrollBar::handle:vertical { background: %1; min-height: 24px; border-radius: 3px; margin: 2px 2px 2px 2px; }"
               "QScrollBar::handle:horizontal { background: %1; min-width: 24px; border-radius: 3px; margin: 2px 2px 2px 2px; }"
               "QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }"
               "QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }")
        .arg(thumb);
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
    // Fusion everywhere (decided 2026-09-29, docs/ui/12 Q-UI-3): the same look on every platform,
    // coloured entirely by the theme. The platform's own preference is kept only as a way back.
    m_nativeStyleName = preferredStyle;
    QApplication::setStyle(new StudioStyle); // Fusion, flattened and painted from the tokens
    installFonts();

    // Editing a colour or the type scale in a debug build has to move the whole window, not only
    // the widgets that ask for a token themselves.
    connect(&Theme::instance(), &Theme::changed, this, [this] { applyTokens(); });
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

void ThemeController::apply(app::ThemeMode mode, const QString &customTheme)
{
    m_mode = mode;
    m_customTheme.clear();
    // A theme somebody added: the platform is told whether it is a dark or a light one. A file that
    // is gone or no longer a theme falls back to the built-in choice.
    const QString file = ThemeFiles::pathOf(customTheme);
    if (!file.isEmpty() && Theme::instance().loadFile(file)) {
        m_customTheme = customTheme;
        QGuiApplication::styleHints()->setColorScheme(Theme::instance().isDark() ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
        applyTokens();
        return;
    }
    const Qt::ColorScheme requested = toColorScheme(mode);

    // Tells the platform (title bar, native dialogs) which scheme GitEase is in; Fusion itself is
    // coloured by the palette below.
    QGuiApplication::styleHints()->setColorScheme(requested);

    // "Same as my computer" is only known once Qt has asked the system; the theme file follows
    // whatever scheme actually ended up in use.
    bool dark = requested == Qt::ColorScheme::Dark;
    if (requested == Qt::ColorScheme::Unknown)
        dark = QGuiApplication::styleHints()->colorScheme() != Qt::ColorScheme::Light;
    Theme::instance().load(dark ? QStringLiteral("dark") : QStringLiteral("light"));
    applyTokens();
}

void ThemeController::applyTokens()
{
    QApplication::setPalette(tokenPalette());
    if (auto *application = qobject_cast<QApplication *>(QCoreApplication::instance()))
        application->setStyleSheet(scrollBarCss());

    // The whole window reads in the theme's own family and body size; every other size on screen is
    // a token above or below this one.
    QApplication::setFont(Theme::instance().font(QStringLiteral("md")));
}

} // namespace gitease::ui
