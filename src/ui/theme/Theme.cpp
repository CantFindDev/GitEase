#include "ui/theme/Theme.h"

#include "core/resources/ResourcePaths.h"

#include <QFile>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>

namespace gitease::ui {
namespace {

// What a token nothing defines paints as. Deliberately hideous: a missing colour should look like
// a mistake on screen, not like a choice someone made.
const QColor kMissingColor = QColor(0xff, 0x00, 0xff);

} // namespace

Theme &Theme::instance()
{
    static Theme shared;
    return shared;
}

bool Theme::load(const QString &name)
{
    m_triedDefaultLoad = true;
    const QString path = core::ResourcePaths::file(QStringLiteral("themes/%1.json").arg(name));
    if (path.isEmpty())
        return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;

    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return false; // a broken theme leaves the last good one in place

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
    const QStringList parts = token.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    QJsonValue value = m_tokens;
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
    return number(QStringLiteral("radius.") + token, 6);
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

int Theme::versionColorCount() const
{
    return int(lookup(QStringLiteral("color.version")).toArray().size());
}

QColor Theme::versionColor(int index) const
{
    const QJsonArray colors = lookup(QStringLiteral("color.version")).toArray();
    if (colors.isEmpty()) {
        if (!m_missing.contains(QStringLiteral("color.version")))
            m_missing.append(QStringLiteral("color.version"));
        return kMissingColor;
    }
    const int wrapped = ((index % colors.size()) + colors.size()) % colors.size();
    const QColor parsed(colors.at(wrapped).toString());
    return parsed.isValid() ? parsed : kMissingColor;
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

} // namespace gitease::ui
