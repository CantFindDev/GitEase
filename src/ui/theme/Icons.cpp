#include "ui/theme/Icons.h"

#include "core/preview/FileKinds.h"
#include "core/resources/ResourcePaths.h"
#include "ui/theme/Theme.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QPainter>
#include <QPixmap>
#include <QScreen>
#include <QSvgRenderer>

namespace gitease::ui {
namespace {

// The sizes an icon is rendered at, from the vector, so no pre-rendered set is ever shipped
// (docs/09). Qt picks the nearest one up and scales it only when a widget asks for something else.
constexpr int kSizes[] = {16, 20, 24, 32, 48};

// What an icon nothing defines paints as. Deliberately hideous, exactly like a missing colour: a
// name that is a typo has to look like a mistake on screen.
const QColor kMissingColor = QColor(0xff, 0x00, 0xff);

// How many real pixels one logical pixel is, so an icon is sharp on a scaled display.
qreal devicePixels()
{
    const QScreen *screen = QGuiApplication::primaryScreen();
    return screen ? screen->devicePixelRatio() : qreal(1);
}

} // namespace

Icons &Icons::instance()
{
    static Icons shared;
    static bool connected = false;
    if (!connected) {
        connected = true;
        // The colour an icon is painted in comes from the theme, so a theme change invalidates every
        // icon already handed out.
        QObject::connect(&Theme::instance(), &Theme::changed, &shared, [] {
            shared.m_cache.clear();
            emit shared.changed();
        });
    }
    return shared;
}

bool Icons::load()
{
    m_triedDefaultLoad = true;
    const QString path = core::ResourcePaths::file(QStringLiteral("icons/icons.json"));
    if (path.isEmpty()) {
        m_lastError = QStringLiteral("icons/icons.json is not there");
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        m_lastError = QStringLiteral("icons/icons.json can't be read");
        return false;
    }

    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        m_lastError = QStringLiteral("icons/icons.json: %1").arg(error.errorString());
        return false; // a broken registry leaves the last good one in place
    }

    const QJsonObject icons = document.object().value(QStringLiteral("icons")).toObject();
    if (icons.isEmpty()) {
        m_lastError = QStringLiteral("icons/icons.json lists no icons");
        return false;
    }

    m_lastError.clear();
    m_icons = icons;
    m_order = icons.keys();
    m_file = path;
    m_folder = QFileInfo(path).absolutePath();
    m_cache.clear();
    clearMissingNames();

    if (m_watcher) {
        const QStringList watched = m_watcher->files() + m_watcher->directories();
        if (!watched.isEmpty())
            m_watcher->removePaths(watched);
        m_watcher->addPath(m_file);
        m_watcher->addPath(m_folder);
    }
    return true;
}

void Icons::ensureLoaded() const
{
    if (!m_icons.isEmpty() || m_triedDefaultLoad)
        return;
    m_triedDefaultLoad = true;
    const_cast<Icons *>(this)->load();
}

QByteArray Icons::paintedSvg(const QString &name, const QColor &color) const
{
    ensureLoaded();
    const QJsonObject entry = m_icons.value(name).toObject();
    const QString fileName = entry.value(QStringLiteral("file")).toString();
    if (fileName.isEmpty() || m_folder.isEmpty())
        return {};
    QFile file(QDir(m_folder).filePath(fileName));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QByteArray svg = file.readAll();
    // The file says currentColor; the theme says which colour that is today. Substituting here
    // rather than relying on the renderer keeps one file working for both themes on every Qt.
    svg.replace("currentColor", color.name(QColor::HexRgb).toUtf8());
    return svg;
}

QPixmap Icons::pixmap(const QString &name, int size, const QString &colorToken) const
{
    return pixmap(name, size, Theme::instance().color(colorToken));
}

QPixmap Icons::pixmap(const QString &name, int size, const QColor &color) const
{
    const QByteArray svg = paintedSvg(name, color);
    const qreal ratio = devicePixels();
    QPixmap canvas(int(size * ratio), int(size * ratio));
    canvas.setDevicePixelRatio(ratio);
    canvas.fill(Qt::transparent);

    if (svg.isEmpty()) {
        if (!m_missing.contains(name))
            m_missing.append(name);
        QPainter painter(&canvas);
        painter.fillRect(QRectF(0, 0, size, size), kMissingColor);
        return canvas;
    }

    QSvgRenderer renderer(svg);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing);
    renderer.render(&painter, QRectF(0, 0, size, size));
    return canvas;
}

QIcon Icons::icon(const QString &name, const QString &colorToken) const
{
    const QString key = name + QLatin1Char('|') + colorToken;
    const auto cached = m_cache.constFind(key);
    if (cached != m_cache.constEnd())
        return *cached;

    QIcon built;
    for (int size : kSizes)
        built.addPixmap(pixmap(name, size, colorToken));
    m_cache.insert(key, built);
    return built;
}

QStringList Icons::names() const
{
    ensureLoaded();
    return m_order;
}

QString Icons::description(const QString &name) const
{
    ensureLoaded();
    return m_icons.value(name).toObject().value(QStringLiteral("what")).toString();
}

QStringList Icons::missingNames() const
{
    return m_missing;
}

void Icons::clearMissingNames()
{
    m_missing.clear();
}

void Icons::setHotReload(bool enabled)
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
        load();
        if (m_watcher && !m_watcher->files().contains(path) && QFile::exists(path))
            m_watcher->addPath(path);
        emit changed();
    });
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &) {
        // A new SVG usually arrives with an edited icons.json, and an edited one has to show up
        // whatever the registry says, so read both again and drop the old drawings.
        load();
        m_cache.clear();
        emit changed();
    });
    if (!m_file.isEmpty()) {
        m_watcher->addPath(m_file);
        m_watcher->addPath(m_folder);
    }
}

QIcon themeIcon(const QString &name, const QString &colorToken)
{
    return Icons::instance().icon(name, colorToken);
}

QPixmap themeIconPixmap(const QString &name, int size, const QString &colorToken)
{
    return Icons::instance().pixmap(name, size, colorToken);
}

QString fileKindIcon(const QString &path)
{
    // FMOD Studio's built banks and project file are sound, though not audio a player can open.
    const QString ending = core::fileEnding(path);
    if (ending == QLatin1StringView("bank") || ending == QLatin1StringView("fspro"))
        return QStringLiteral("file-audio");
    switch (core::categoryFor(path)) {
    case core::FileCategory::Picture:
        return QStringLiteral("file-image");
    case core::FileCategory::Video:
        return QStringLiteral("file-video");
    case core::FileCategory::Model:
        return QStringLiteral("file-3d");
    case core::FileCategory::Audio:
        return QStringLiteral("file-audio");
    case core::FileCategory::Text:
        return QStringLiteral("file-text");
    case core::FileCategory::Code:
        return QStringLiteral("file-code");
    case core::FileCategory::Archive:
        return QStringLiteral("file-archive");
    case core::FileCategory::Other:
        break;
    }
    return QStringLiteral("file");
}

QString kindColorToken(const QString &iconName)
{
    static const QHash<QString, QString> kinds{
        {QStringLiteral("file-image"), QStringLiteral("picture")},
        {QStringLiteral("file-video"), QStringLiteral("video")},
        {QStringLiteral("file-3d"), QStringLiteral("model")},
        {QStringLiteral("file-audio"), QStringLiteral("audio")},
        {QStringLiteral("file-text"), QStringLiteral("text")},
        {QStringLiteral("markdown"), QStringLiteral("text")},
        {QStringLiteral("file-code"), QStringLiteral("code")},
        {QStringLiteral("file-archive"), QStringLiteral("archive")},
        {QStringLiteral("material"), QStringLiteral("unreal")},
        {QStringLiteral("unreal-level"), QStringLiteral("unreal")},
        {QStringLiteral("unreal-blueprint"), QStringLiteral("unreal")},
        {QStringLiteral("unreal-data"), QStringLiteral("unreal")},
        {QStringLiteral("unreal-input"), QStringLiteral("unreal")},
        {QStringLiteral("unreal-effect"), QStringLiteral("unreal")},
        {QStringLiteral("unreal-interface"), QStringLiteral("unreal")},
    };
    const auto kind = kinds.constFind(iconName);
    return kind == kinds.constEnd() ? QStringLiteral("color.text.muted") : QStringLiteral("color.kind.") + *kind;
}

QString unrealKindIcon(const QString &unrealKind)
{
    static const QHash<QString, QString> icons{
        {QStringLiteral("level"), QStringLiteral("unreal-level")},
        {QStringLiteral("blueprint"), QStringLiteral("unreal-blueprint")},
        {QStringLiteral("material"), QStringLiteral("material")},
        {QStringLiteral("mesh"), QStringLiteral("file-3d")},
        {QStringLiteral("skeleton"), QStringLiteral("file-3d")},
        {QStringLiteral("animation"), QStringLiteral("file-video")},
        {QStringLiteral("texture"), QStringLiteral("file-image")},
        {QStringLiteral("sound"), QStringLiteral("file-audio")},
        {QStringLiteral("effect"), QStringLiteral("unreal-effect")},
        {QStringLiteral("interface"), QStringLiteral("unreal-interface")},
        {QStringLiteral("data"), QStringLiteral("unreal-data")},
        {QStringLiteral("input"), QStringLiteral("unreal-input")},
    };
    return icons.value(unrealKind, QStringLiteral("file"));
}

} // namespace gitease::ui
