#include "ui/theme/Mascot.h"

#include "core/resources/ResourcePaths.h"
#include "ui/theme/Theme.h"

#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QRandomGenerator>
#include <QScreen>
#include <QSvgRenderer>

namespace gitease::ui {
namespace {

/// What a face with no file paints as, the same as a missing colour or icon.
const QColor kMissingColor = QColor(0xff, 0x00, 0xff);

/// Below this many logical pixels a capybara is drawn closer up.
constexpr int kCloseUpBelow = 40;
/// The part of the 256 tile a close-up shows: the face and its head item, less of the water.
constexpr QRectF kCloseUpBox(28, 30, 200, 200);

/// One kind of part as parts.json lists it: the SVG of each id, the ids in order, and the ids a
/// capybara made by chance may get.
struct PartTable {
    QHash<QString, QString> svg;
    QStringList order;
    QStringList cheerful;
};

/// Everything parts.json holds, read once.
struct Parts {
    PartTable palettes; ///< svg holds the water; `tiles` the tile's colour
    QHash<QString, QString> tiles;
    PartTable eyes;
    PartTable mouths;
    PartTable items;
    QString body;
    bool found = false;
};

/// Reads one list of parts.json into a table.
PartTable readTable(const QJsonArray &list, const QString &svgKey)
{
    PartTable table;
    for (const QJsonValue &value : list) {
        const QJsonObject entry = value.toObject();
        const QString id = entry.value(QStringLiteral("id")).toString();
        table.svg.insert(id, entry.value(svgKey).toString());
        table.order.append(id);
        if (entry.value(QStringLiteral("random")).toBool())
            table.cheerful.append(id);
    }
    return table;
}

/// The parts, read from resources/mascot/parts.json on first use.
const Parts &parts()
{
    static const Parts read = [] {
        Parts loaded;
        QFile file(core::ResourcePaths::file(QStringLiteral("mascot/parts.json")));
        if (!file.open(QIODevice::ReadOnly))
            return loaded;
        const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
        const QJsonArray palettes = root.value(QStringLiteral("palettes")).toArray();
        loaded.palettes = readTable(palettes, QStringLiteral("water"));
        for (const QJsonValue &value : palettes)
            loaded.tiles.insert(value.toObject().value(QStringLiteral("id")).toString(), value.toObject().value(QStringLiteral("tile")).toString());
        loaded.eyes = readTable(root.value(QStringLiteral("eyes")).toArray(), QStringLiteral("svg"));
        loaded.mouths = readTable(root.value(QStringLiteral("mouths")).toArray(), QStringLiteral("svg"));
        loaded.items = readTable(root.value(QStringLiteral("items")).toArray(), QStringLiteral("svg"));
        loaded.body = root.value(QStringLiteral("body")).toString();
        loaded.found = !loaded.body.isEmpty() && !loaded.palettes.order.isEmpty();
        return loaded;
    }();
    return read;
}

/// The table of one kind of part.
const PartTable &tableOf(CapybaraPart part)
{
    switch (part) {
    case CapybaraPart::Palette:
        return parts().palettes;
    case CapybaraPart::Eyes:
        return parts().eyes;
    case CapybaraPart::Mouth:
        return parts().mouths;
    case CapybaraPart::Item:
        break;
    }
    return parts().items;
}

/// What a capybara made by chance is picked from.
core::Capybara::Choices cheerfulChoices()
{
    return {parts().palettes.cheerful, parts().eyes.cheerful, parts().mouths.cheerful, parts().items.cheerful};
}

/// The file name of a face, without its folder or extension.
QString faceName(MascotFace face)
{
    switch (face) {
    case MascotFace::Calm:
        return QStringLiteral("calm");
    case MascotFace::Happy:
        return QStringLiteral("happy");
    case MascotFace::Joy:
        return QStringLiteral("joy");
    case MascotFace::Party:
        return QStringLiteral("party");
    case MascotFace::Wink:
        return QStringLiteral("wink");
    case MascotFace::Sparkle:
        return QStringLiteral("sparkle");
    case MascotFace::Love:
        return QStringLiteral("love");
    case MascotFace::Surprised:
        return QStringLiteral("surprised");
    case MascotFace::Worried:
        return QStringLiteral("worried");
    case MascotFace::Sad:
        return QStringLiteral("sad");
    }
    return QStringLiteral("calm");
}

} // namespace

QPixmap mascotPixmap(MascotFace face, int size)
{
    static QHash<quint64, QPixmap> drawn;
    const QScreen *screen = QGuiApplication::primaryScreen();
    const qreal ratio = screen ? screen->devicePixelRatio() : qreal(1);
    const int pixels = int(size * ratio);
    const quint64 key = (quint64(face) << 32) | quint64(pixels);
    const auto cached = drawn.constFind(key);
    if (cached != drawn.constEnd())
        return *cached;

    QPixmap canvas(pixels, pixels);
    canvas.setDevicePixelRatio(ratio);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing);
    QSvgRenderer renderer(core::ResourcePaths::file(QStringLiteral("mascot/") + faceName(face) + QStringLiteral(".svg")));
    if (renderer.isValid())
        renderer.render(&painter, QRectF(0, 0, size, size));
    else
        painter.fillRect(QRectF(0, 0, size, size), kMissingColor);
    painter.end();
    drawn.insert(key, canvas);
    return canvas;
}

QStringList capybaraChoices(CapybaraPart part)
{
    return tableOf(part).order;
}

QString capybaraPartOf(const core::CapybaraLook &look, CapybaraPart part)
{
    switch (part) {
    case CapybaraPart::Palette:
        return look.palette;
    case CapybaraPart::Eyes:
        return look.eyes;
    case CapybaraPart::Mouth:
        return look.mouth;
    case CapybaraPart::Item:
        break;
    }
    return look.item;
}

core::CapybaraLook withCapybaraPart(core::CapybaraLook look, CapybaraPart part, const QString &id)
{
    switch (part) {
    case CapybaraPart::Palette:
        look.palette = id;
        break;
    case CapybaraPart::Eyes:
        look.eyes = id;
        break;
    case CapybaraPart::Mouth:
        look.mouth = id;
        break;
    case CapybaraPart::Item:
        look.item = id;
        break;
    }
    return look;
}

core::CapybaraLook capybaraFor(const QString &seed)
{
    static QHash<QString, core::CapybaraLook> known;
    const auto found = known.constFind(seed);
    if (found != known.constEnd())
        return *found;
    const core::CapybaraLook look = core::Capybara::lookFor(seed, cheerfulChoices());
    known.insert(seed, look);
    return look;
}

core::CapybaraLook randomCapybara()
{
    return core::Capybara::lookFor(QString::number(QRandomGenerator::global()->generate64()), cheerfulChoices());
}

QImage capybaraImage(const core::CapybaraLook &look, int pixels, bool closeUp)
{
    QImage canvas(pixels, pixels, QImage::Format_ARGB32_Premultiplied);
    const Parts &all = parts();
    if (!all.found) {
        canvas.fill(kMissingColor);
        return canvas;
    }
    const QString svg = QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 256 256\">"
                                       "<rect width=\"256\" height=\"256\" fill=\"%1\"/>%2%3%4%5%6</svg>")
                            .arg(all.tiles.value(look.palette, all.tiles.value(all.palettes.order.constFirst())),
                                 all.items.svg.value(look.item), all.body, all.mouths.svg.value(look.mouth),
                                 all.eyes.svg.value(look.eyes),
                                 all.palettes.svg.value(look.palette, all.palettes.svg.value(all.palettes.order.constFirst())));
    canvas.fill(Qt::transparent);
    QSvgRenderer renderer(svg.toUtf8());
    if (closeUp)
        renderer.setViewBox(kCloseUpBox);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing);
    renderer.render(&painter, QRectF(0, 0, pixels, pixels));
    return canvas;
}

QPixmap capybaraPixmap(const core::CapybaraLook &look, int side)
{
    static QHash<QString, QPixmap> drawn;
    const QScreen *screen = QGuiApplication::primaryScreen();
    const qreal ratio = screen ? screen->devicePixelRatio() : qreal(1);
    const int pixels = std::max(1, int(side * ratio));
    const QString key = look.palette + QLatin1Char('/') + look.eyes + QLatin1Char('/') + look.mouth + QLatin1Char('/') + look.item
                        + QLatin1Char('@') + QString::number(pixels);
    const auto cached = drawn.constFind(key);
    if (cached != drawn.constEnd())
        return *cached;
    QPixmap picture = QPixmap::fromImage(capybaraImage(look, pixels, side < kCloseUpBelow));
    picture.setDevicePixelRatio(ratio);
    drawn.insert(key, picture);
    return picture;
}

QPixmap themeMascot(MascotFace face, const QString &sizeToken)
{
    return mascotPixmap(face, Theme::instance().size(QStringLiteral("mascot.") + sizeToken, 96));
}

QString tutorialMascotFile(const QString &stepId)
{
    return core::ResourcePaths::file(QStringLiteral("mascot/tutorial/capybara_") + stepId + QStringLiteral(".svg"));
}

QPixmap tutorialMascot(const QString &stepId, const QString &fallbackFace, const QString &sizeToken)
{
    const int size = Theme::instance().size(QStringLiteral("mascot.") + sizeToken, 96);
    const QString file = tutorialMascotFile(stepId);
    if (!stepId.isEmpty() && QFileInfo::exists(file)) {
        static QHash<QString, QPixmap> drawn;
        const QScreen *screen = QGuiApplication::primaryScreen();
        const qreal ratio = screen ? screen->devicePixelRatio() : qreal(1);
        const QString key = file + QLatin1Char('@') + QString::number(int(size * ratio));
        if (const auto cached = drawn.constFind(key); cached != drawn.constEnd())
            return *cached;
        QSvgRenderer renderer(file);
        if (renderer.isValid()) {
            QPixmap canvas(int(size * ratio), int(size * ratio));
            canvas.setDevicePixelRatio(ratio);
            canvas.fill(Qt::transparent);
            QPainter painter(&canvas);
            painter.setRenderHint(QPainter::Antialiasing);
            renderer.render(&painter, QRectF(0, 0, size, size));
            painter.end();
            drawn.insert(key, canvas);
            return canvas;
        }
    }
    for (int face = int(MascotFace::Calm); face <= int(MascotFace::Sad); ++face) {
        if (faceName(MascotFace(face)) == fallbackFace)
            return mascotPixmap(MascotFace(face), size);
    }
    return mascotPixmap(MascotFace::Wink, size);
}

} // namespace gitease::ui
