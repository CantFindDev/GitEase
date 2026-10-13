#pragma once

#include <QColor>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace gitease::ui {

/// A group of colours the theme editor lists together ("Backgrounds", "Words").
struct ThemeSlotGroup {
    QString id;         ///< what its wording is under: themeEditor.group.<id>
    QStringList tokens; ///< its slots in order; a colour of a list is "color.version.3"
};

/// A theme while it is being edited (Settings → Look → Edit themes…): every colour of a built-in
/// theme or of one somebody made, as slots that can be read, changed and put back, and the file
/// it is saved as. Pure: it reads the theme files and touches nothing on screen.
class ThemeDraft final {
public:
    /// The built-in Dark or Light theme, to look at or to start a theme of one's own from.
    static ThemeDraft builtIn(bool dark);
    /// The theme kept at `path` (ui/theme/ThemeFiles), or nothing when it can't be used.
    static std::optional<ThemeDraft> fromFile(const QString &path);

    /// The wording key part of `token`: "bg_base" for "color.bg.base", "version" for "color.version.3".
    static QString slotId(const QString &token);
    /// Which colour of its list `token` is, from 1, or 0 when it is a colour of its own.
    static int slotNumber(const QString &token);
    /// WCAG 2 contrast between two colours, 1 to 21.
    static double contrast(const QColor &a, const QColor &b);

    bool isDark() const { return m_dark; }
    /// The slots, grouped as resources/themes/_editor.json says; colours the file leaves out come
    /// last under "other", so a new token is never unreachable.
    QList<ThemeSlotGroup> groups() const;

    QColor color(const QString &token) const;
    void setColor(const QString &token, const QColor &color);
    /// What the built-in theme this one is laid over has in `token`.
    QColor presetColor(const QString &token) const;
    /// Whether anything was changed since the draft was read or last marked as saved.
    bool isChanged() const { return m_tokens != m_saved; }
    /// Takes every change since then back.
    void undoChanges() { m_tokens = m_saved; }
    /// What is there now is what is kept.
    void markSaved() { m_saved = m_tokens; }

    /// Whether ordinary words would be hard to read on the main backgrounds (under 3:1): what the
    /// editor asks about before keeping a theme nobody could find their way back out of.
    bool isHardToRead() const;

    /// The whole theme, for Theme::preview.
    QJsonObject tokens() const { return m_tokens; }
    /// The file to keep it as, called `name`: its colours and which built-in theme it is laid over,
    /// so sizes and anything a later GitEase adds still come from that one.
    QByteArray toJson(const QString &name) const;

private:
    QJsonObject m_tokens; ///< every token, as shown now
    QJsonObject m_saved;  ///< as read or last saved
    QJsonObject m_preset; ///< the built-in theme underneath
    bool m_dark = true;
};

} // namespace gitease::ui
