#include "ui/theme/Theme.h"

#include "core/resources/ResourcePaths.h"

#include <QApplication>
#include <QFile>
#include <QFileSystemWatcher>
#include <QFontMetrics>
#include <QJsonArray>
#include <QJsonDocument>

namespace gitease::ui {
namespace {

// What a token nothing defines paints as. Deliberately hideous: a missing colour should look like
// a mistake on screen, not like a choice someone made.
const QColor kMissingColor = QColor(0xff, 0x00, 0xff);

// The value at a dotted path inside an object, or an undefined value. Shared by the token lookup
// and by the schema check, which reads the same paths out of a file before it is accepted.
QJsonValue valueAt(const QJsonObject &root, const QString &token)
{
    QJsonValue value = root;
    const QStringList parts = token.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        if (!value.isObject())
            return {};
        const QJsonObject object = value.toObject();
        const auto it = object.constFind(part);
        if (it == object.constEnd())
            return {};
        value = *it;
    }
    return value;
}

// Whether a value is the kind of thing _schema.json says belongs at that token.
bool matchesKind(const QJsonValue &value, const QString &kind)
{
    const auto isColor = [](const QJsonValue &v) {
        return v.isString() && QColor::isValidColorName(v.toString());
    };
    if (kind == QLatin1String("color"))
        return isColor(value);
    if (kind == QLatin1String("number"))
        return value.isDouble();
    if (kind == QLatin1String("string"))
        return value.isString();
    if (kind == QLatin1String("colorArray") || kind == QLatin1String("stringArray")) {
        if (!value.isArray())
            return false;
        const QJsonArray array = value.toArray();
        if (array.isEmpty())
            return false;
        for (const QJsonValue &entry : array) {
            if (kind == QLatin1String("colorArray") ? !isColor(entry) : !entry.isString())
                return false;
        }
        return true;
    }
    return true; // a kind the schema invented and the code doesn't know is not the file's fault
}

// Checks a theme against resources/themes/_schema.json. Returns the complaint about the first
// token that is missing or holds the wrong kind of value, or an empty string when the file is
// good. A missing or broken schema checks nothing, because it must never stop GitEase starting.
QString schemaComplaint(const QJsonObject &theme)
{
    const QString path = core::ResourcePaths::file(QStringLiteral("themes/_schema.json"));
    if (path.isEmpty())
        return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonObject schema = QJsonDocument::fromJson(file.readAll()).object();
    const QJsonObject tokens = schema.value(QStringLiteral("tokens")).toObject();
    for (auto it = tokens.constBegin(); it != tokens.constEnd(); ++it) {
        const QJsonValue value = valueAt(theme, it.key());
        if (value.isUndefined() || value.isNull())
            return QStringLiteral("%1 is missing").arg(it.key());
        if (!matchesKind(value, it.value().toString()))
            return QStringLiteral("%1 should be a %2").arg(it.key(), it.value().toString());
    }
    return {};
}

} // namespace

Theme &Theme::instance()
{
    static Theme shared;
    return shared;
}

bool Theme::load(const QString &name)
{
    m_triedDefaultLoad = true;
    const QString relative = QStringLiteral("themes/%1.json").arg(name);
    const QString path = core::ResourcePaths::file(relative);
    if (path.isEmpty()) {
        m_lastError = QStringLiteral("%1 is not there").arg(relative);
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        m_lastError = QStringLiteral("%1 can't be read").arg(relative);
        return false;
    }

    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        // A broken theme leaves the last good one in place.
        m_lastError = QStringLiteral("%1: %2").arg(relative, error.errorString());
        return false;
    }

    // The schema is what turns a typo into a sentence naming the token, instead of one magenta
    // panel somewhere that nobody notices until a screenshot.
    const QString complaint = schemaComplaint(document.object());
    if (!complaint.isEmpty()) {
        m_lastError = QStringLiteral("%1: %2").arg(relative, complaint);
        return false;
    }

    m_lastError.clear();
    m_tokens = document.object();
    m_name = name;
    m_file = path;
    clearMissingTokens();

    if (m_watcher) {
        const QStringList watched = m_watcher->files();
        if (!watched.isEmpty())
            m_watcher->removePaths(watched);
        m_watcher->addPath(m_file);
    }
    return true;
}

void Theme::ensureLoaded() const
{
    if (!m_tokens.isEmpty() || m_triedDefaultLoad)
        return;
    m_triedDefaultLoad = true;
    const_cast<Theme *>(this)->load(QStringLiteral("dark"));
}

QJsonValue Theme::lookup(const QString &token) const
{
    ensureLoaded();
    return valueAt(m_tokens, token);
}

QColor Theme::color(const QString &token) const
{
    const QJsonValue value = lookup(token);
    if (!value.isString()) {
        if (!m_missing.contains(token))
            m_missing.append(token);
        return kMissingColor;
    }
    const QColor parsed(value.toString());
    return parsed.isValid() ? parsed : kMissingColor;
}

QColor Theme::colorWithAlpha(const QString &token, const QString &alphaToken) const
{
    QColor tinted = color(token);
    tinted.setAlphaF(float(alpha(alphaToken)));
    return tinted;
}

int Theme::number(const QString &token, int fallback) const
{
    const QJsonValue value = lookup(token);
    if (!value.isDouble()) {
        if (!m_missing.contains(token))
            m_missing.append(token);
        return fallback;
    }
    return value.toInt();
}

double Theme::alpha(const QString &token, double fallback) const
{
    const QJsonValue value = lookup(token);
    if (!value.isDouble()) {
        if (!m_missing.contains(token))
            m_missing.append(token);
        return fallback;
    }
    return value.toDouble();
}

int Theme::space(const QString &token) const
{
    return number(QStringLiteral("space.") + token, 8);
}

int Theme::radius(const QString &token) const
{
    return number(QStringLiteral("radius.") + token, 8);
}

int Theme::size(const QString &token, int fallback) const
{
    return number(QStringLiteral("size.") + token, fallback);
}

int Theme::rowHeight(const QString &sizeToken, const QFont &font, int verticalPadding) const
{
    const int textHeight = QFontMetrics(font).height() + 2 * qMax(0, verticalPadding);
    return qMax(size(sizeToken, textHeight), textHeight);
}

QStringList Theme::families(const QString &token) const
{
    QStringList names;
    const QJsonArray array = lookup(token).toArray();
    for (const QJsonValue &entry : array) {
        if (entry.isString())
            names.append(entry.toString());
    }
    if (names.isEmpty() && !m_missing.contains(token))
        m_missing.append(token);
    return names;
}

void Theme::setSystemFontScale(double scale)
{
    m_systemFontScale = scale > 0.0 ? scale : 1.0;
}

QFont Theme::font(const QString &sizeToken) const
{
    QFont result = QApplication::font();
    const QStringList names = families(QStringLiteral("type.family"));
    if (!names.isEmpty())
        result.setFamilies(names);
    const QString token = QStringLiteral("type.size.") + sizeToken;
    const int size = number(token, 0);
    if (size > 0)
        result.setPointSizeF(size * m_systemFontScale);
    return result;
}

QFont Theme::monoFont(const QString &sizeToken) const
{
    QFont result = font(sizeToken);
    const QStringList names = families(QStringLiteral("type.mono"));
    if (!names.isEmpty())
        result.setFamilies(names);
    result.setStyleHint(QFont::Monospace);
    return result;
}

QString Theme::tintedBoxCss(const QString &colorToken, const QString &fillAlphaToken,
                            const QString &borderAlphaToken, const QString &radiusToken) const
{
    const QColor base = color(colorToken);
    const auto rgba = [&base](double a) {
        return QStringLiteral("rgba(%1,%2,%3,%4)")
            .arg(base.red()).arg(base.green()).arg(base.blue()).arg(a);
    };
    return QStringLiteral("background: %1; border: 1px solid %2; border-radius: %3px;")
        .arg(rgba(alpha(fillAlphaToken)), rgba(alpha(borderAlphaToken)))
        .arg(radius(radiusToken));
}

QColor Theme::listColor(const QString &token, int index) const
{
    const QJsonArray colors = lookup(token).toArray();
    if (colors.isEmpty()) {
        if (!m_missing.contains(token))
            m_missing.append(token);
        return kMissingColor;
    }
    const int wrapped = ((index % colors.size()) + colors.size()) % colors.size();
    const QColor parsed(colors.at(wrapped).toString());
    return parsed.isValid() ? parsed : kMissingColor;
}

int Theme::versionColorCount() const
{
    return int(lookup(QStringLiteral("color.version")).toArray().size());
}

QColor Theme::versionColor(int index) const
{
    return listColor(QStringLiteral("color.version"), index);
}

int Theme::avatarColorCount() const
{
    return int(lookup(QStringLiteral("color.avatar")).toArray().size());
}

QColor Theme::avatarColor(int index) const
{
    return listColor(QStringLiteral("color.avatar"), index);
}

QStringList Theme::missingTokens() const
{
    return m_missing;
}

void Theme::clearMissingTokens()
{
    m_missing.clear();
}

void Theme::setHotReload(bool enabled)
{
    if (enabled == (m_watcher != nullptr))
        return;
    if (!enabled) {
        delete m_watcher;
        m_watcher = nullptr;
        return;
    }
    m_watcher = new QFileSystemWatcher(this);
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &path) {
        // Editors often replace a file instead of writing into it, which drops the watch.
        load(m_name);
        if (m_watcher && !m_watcher->files().contains(path) && QFile::exists(path))
            m_watcher->addPath(path);
        emit changed();
    });
    if (!m_file.isEmpty())
        m_watcher->addPath(m_file);
}

QColor themeColor(const QString &token)
{
    return Theme::instance().color(token);
}

int themeSpace(const QString &token)
{
    return Theme::instance().space(token);
}

int themeRadius(const QString &token)
{
    return Theme::instance().radius(token);
}

int themeSize(const QString &token, int fallback)
{
    return Theme::instance().size(token, fallback);
}

QFont themeFont(const QString &sizeToken)
{
    return Theme::instance().font(sizeToken);
}

QFont themeMonoFont(const QString &sizeToken)
{
    return Theme::instance().monoFont(sizeToken);
}

} // namespace gitease::ui
