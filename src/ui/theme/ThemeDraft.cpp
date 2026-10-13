#include "ui/theme/ThemeDraft.h"

#include "core/resources/ResourcePaths.h"
#include "ui/theme/Theme.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace gitease::ui {
namespace {

/// Words under this contrast on a background can't be read comfortably by anybody.
constexpr double kLeastReadable = 3.0;

/// The value at `parts` inside `value`: a name steps into an object, a number into a list.
QJsonValue valueAt(const QJsonValue &value, const QStringList &parts, qsizetype from = 0)
{
    if (from == parts.size())
        return value;
    if (value.isObject())
        return valueAt(value.toObject().value(parts.at(from)), parts, from + 1);
    if (value.isArray()) {
        bool isNumber = false;
        const int index = parts.at(from).toInt(&isNumber);
        const QJsonArray array = value.toArray();
        if (isNumber && index >= 0 && index < array.size())
            return valueAt(array.at(index), parts, from + 1);
    }
    return {};
}

/// `value` with what is at `parts` replaced by `leaf`; a path that is not there changes nothing.
QJsonValue withValueAt(const QJsonValue &value, const QStringList &parts, const QJsonValue &leaf, qsizetype from = 0)
{
    if (from == parts.size())
        return leaf;
    if (value.isObject()) {
        QJsonObject object = value.toObject();
        const auto it = object.constFind(parts.at(from));
        if (it == object.constEnd())
            return value;
        object.insert(parts.at(from), withValueAt(*it, parts, leaf, from + 1));
        return object;
    }
    if (value.isArray()) {
        bool isNumber = false;
        const int index = parts.at(from).toInt(&isNumber);
        QJsonArray array = value.toArray();
        if (!isNumber || index < 0 || index >= array.size())
            return value;
        array.replace(index, withValueAt(array.at(index), parts, leaf, from + 1));
        return array;
    }
    return value;
}

/// The parts of a dotted token.
QStringList partsOf(const QString &token)
{
    return token.split(QLatin1Char('.'), Qt::SkipEmptyParts);
}

/// The colour at `token` in `tokens`, or an invalid one.
QColor colorAt(const QJsonObject &tokens, const QString &token)
{
    const QJsonValue value = valueAt(tokens, partsOf(token));
    return value.isString() ? QColor(value.toString()) : QColor();
}

/// A JSON file of resources/themes as an object, or an empty one.
QJsonObject themeResource(const QString &name)
{
    QFile file(core::ResourcePaths::file(QStringLiteral("themes/") + name));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

/// WCAG 2 relative luminance of a colour.
double luminance(const QColor &color)
{
    const auto channel = [](double value) { return value <= 0.03928 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4); };
    return 0.2126 * channel(color.redF()) + 0.7152 * channel(color.greenF()) + 0.0722 * channel(color.blueF());
}

} // namespace

ThemeDraft ThemeDraft::builtIn(bool dark)
{
    ThemeDraft draft;
    draft.m_dark = dark;
    draft.m_preset = Theme::builtInTokens(dark);
    draft.m_tokens = draft.m_preset;
    draft.m_saved = draft.m_preset;
    return draft;
}

std::optional<ThemeDraft> ThemeDraft::fromFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    Theme::FileInfo info;
    QJsonObject tokens;
    if (!Theme::fileComplaint(file.readAll(), &info, &tokens).isEmpty())
        return std::nullopt;
    ThemeDraft draft;
    draft.m_dark = info.dark;
    draft.m_preset = Theme::builtInTokens(info.dark);
    draft.m_tokens = tokens;
    draft.m_saved = tokens;
    return draft;
}

QString ThemeDraft::slotId(const QString &token)
{
    QStringList parts = partsOf(token);
    if (!parts.isEmpty() && parts.first() == QLatin1String("color"))
        parts.removeFirst();
    if (slotNumber(token) > 0)
        parts.removeLast();
    return parts.join(QLatin1Char('_'));
}

int ThemeDraft::slotNumber(const QString &token)
{
    bool isNumber = false;
    const int index = token.section(QLatin1Char('.'), -1).toInt(&isNumber);
    return isNumber ? index + 1 : 0;
}

double ThemeDraft::contrast(const QColor &a, const QColor &b)
{
    const double la = luminance(a);
    const double lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

QList<ThemeSlotGroup> ThemeDraft::groups() const
{
    QList<ThemeSlotGroup> groups;
    QSet<QString> listed;
    // A colour of its own is one slot, a list of colours one slot each; anything else is no colour.
    const auto addSlots = [this, &listed](ThemeSlotGroup &group, const QString &token) {
        if (listed.contains(token))
            return;
        const QJsonValue value = valueAt(m_tokens, partsOf(token));
        if (value.isString()) {
            group.tokens.append(token);
        } else if (value.isArray()) {
            for (qsizetype i = 0; i < value.toArray().size(); ++i)
                group.tokens.append(token + QLatin1Char('.') + QString::number(i));
        } else {
            return;
        }
        listed.insert(token);
    };
    const QJsonArray wanted = themeResource(QStringLiteral("_editor.json")).value(QStringLiteral("groups")).toArray();
    for (const QJsonValue &entry : wanted) {
        ThemeSlotGroup group;
        group.id = entry.toObject().value(QStringLiteral("id")).toString();
        const QJsonArray tokens = entry.toObject().value(QStringLiteral("tokens")).toArray();
        for (const QJsonValue &token : tokens)
            addSlots(group, token.toString());
        if (!group.id.isEmpty() && !group.tokens.isEmpty())
            groups.append(group);
    }
    ThemeSlotGroup other;
    other.id = QStringLiteral("other");
    const QJsonObject kinds = themeResource(QStringLiteral("_schema.json")).value(QStringLiteral("tokens")).toObject();
    for (auto it = kinds.constBegin(); it != kinds.constEnd(); ++it) {
        if (it.value().toString() == QLatin1String("color") || it.value().toString() == QLatin1String("colorArray"))
            addSlots(other, it.key());
    }
    if (!other.tokens.isEmpty())
        groups.append(other);
    return groups;
}

QColor ThemeDraft::color(const QString &token) const
{
    return colorAt(m_tokens, token);
}

void ThemeDraft::setColor(const QString &token, const QColor &color)
{
    if (!color.isValid())
        return;
    m_tokens = withValueAt(m_tokens, partsOf(token), color.name(QColor::HexRgb).toUpper()).toObject();
}

QColor ThemeDraft::presetColor(const QString &token) const
{
    return colorAt(m_preset, token);
}

bool ThemeDraft::isHardToRead() const
{
    const QColor words = color(QStringLiteral("color.text.primary"));
    for (const QString &surface : {QStringLiteral("color.bg.base"), QStringLiteral("color.bg.panel"), QStringLiteral("color.bg.card")}) {
        if (contrast(words, color(surface)) < kLeastReadable)
            return true;
    }
    return false;
}

QByteArray ThemeDraft::toJson(const QString &name) const
{
    QJsonObject file;
    file.insert(QStringLiteral("_name"), name);
    file.insert(QStringLiteral("_base"), m_dark ? QStringLiteral("dark") : QStringLiteral("light"));
    QJsonObject colors = m_tokens.value(QStringLiteral("color")).toObject();
    // The notes in the built-in files are about GitEase's own palette, not somebody's copy of it.
    for (const QString &key : colors.keys()) {
        if (key.startsWith(QLatin1Char('_')))
            colors.remove(key);
    }
    file.insert(QStringLiteral("color"), colors);
    return QJsonDocument(file).toJson(QJsonDocument::Indented);
}

} // namespace gitease::ui
