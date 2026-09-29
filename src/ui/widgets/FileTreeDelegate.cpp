#include "ui/widgets/FileTreeDelegate.h"
#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "core/i18n/Localization.h"
#include "ui/theme/Theme.h"

#include "core/fs/PathUtils.h"
#include "core/model/FileTreeModel.h"
#include "core/parsing/DiffParser.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QHelpEvent>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QLocale>
#include <QMouseEvent>
#include <QStyleOptionButton>
#include <QPainter>
#include <QToolTip>

#include <algorithm>

namespace gitease::ui {
namespace {

constexpr int kPadding = 6;

// Above this, a picture is left to the preview pane: decoding it for a 16-pixel row is not worth
// the wait in a list that repaints while the person scrolls.
constexpr qint64 kMaxThumbnailBytes = 20 * 1024 * 1024;

/// Below this row width the Size column is left out, so the name keeps its room. The row is what
/// the delegate can measure; 420 px of row is about the 640 px of workspace docs/ui/05 §1c names.
constexpr int kSizeColumnMinRowWidth = 420;

core::ChangeKind kindOf(const QModelIndex &index)
{
    return core::ChangeKind(index.data(core::FileTreeModel::KindRole).toInt());
}

bool isFolder(const QModelIndex &index)
{
    return index.data(core::FileTreeModel::IsFolderRole).toBool();
}

// Which picture a file gets from its name. The kinds match the big-file presets, so a project full
// of .psd files reads as pictures rather than as rows of identical page icons.
QString iconForPath(const QString &path)
{
    const QString suffix = path.section(QLatin1Char('.'), -1).toLower();
    static const QHash<QString, QString> bySuffix{
        {QStringLiteral("png"), QStringLiteral("file-image")},
        {QStringLiteral("jpg"), QStringLiteral("file-image")},
        {QStringLiteral("jpeg"), QStringLiteral("file-image")},
        {QStringLiteral("gif"), QStringLiteral("file-image")},
        {QStringLiteral("bmp"), QStringLiteral("file-image")},
        {QStringLiteral("webp"), QStringLiteral("file-image")},
        {QStringLiteral("tif"), QStringLiteral("file-image")},
        {QStringLiteral("tiff"), QStringLiteral("file-image")},
        {QStringLiteral("svg"), QStringLiteral("file-image")},
        {QStringLiteral("psd"), QStringLiteral("file-image")},
        {QStringLiteral("psb"), QStringLiteral("file-image")},
        {QStringLiteral("ai"), QStringLiteral("file-image")},
        {QStringLiteral("xcf"), QStringLiteral("file-image")},
        {QStringLiteral("kra"), QStringLiteral("file-image")},
        {QStringLiteral("clip"), QStringLiteral("file-image")},
        {QStringLiteral("mp4"), QStringLiteral("file-video")},
        {QStringLiteral("mov"), QStringLiteral("file-video")},
        {QStringLiteral("avi"), QStringLiteral("file-video")},
        {QStringLiteral("mkv"), QStringLiteral("file-video")},
        {QStringLiteral("webm"), QStringLiteral("file-video")},
        {QStringLiteral("m4v"), QStringLiteral("file-video")},
        {QStringLiteral("wmv"), QStringLiteral("file-video")},
        {QStringLiteral("mpg"), QStringLiteral("file-video")},
        {QStringLiteral("mpeg"), QStringLiteral("file-video")},
        {QStringLiteral("tga"), QStringLiteral("file-image")},
        {QStringLiteral("stl"), QStringLiteral("file-3d")},
        {QStringLiteral("ply"), QStringLiteral("file-3d")},
        {QStringLiteral("dae"), QStringLiteral("file-3d")},
        {QStringLiteral("wav"), QStringLiteral("file-audio")},
        {QStringLiteral("mp3"), QStringLiteral("file-audio")},
        {QStringLiteral("ogg"), QStringLiteral("file-audio")},
        {QStringLiteral("flac"), QStringLiteral("file-audio")},
        {QStringLiteral("blend"), QStringLiteral("file-3d")},
        {QStringLiteral("fbx"), QStringLiteral("file-3d")},
        {QStringLiteral("obj"), QStringLiteral("file-3d")},
        {QStringLiteral("gltf"), QStringLiteral("file-3d")},
        {QStringLiteral("glb"), QStringLiteral("file-3d")},
        {QStringLiteral("zip"), QStringLiteral("file-archive")},
        {QStringLiteral("rar"), QStringLiteral("file-archive")},
        {QStringLiteral("7z"), QStringLiteral("file-archive")},
        {QStringLiteral("tar"), QStringLiteral("file-archive")},
        {QStringLiteral("gz"), QStringLiteral("file-archive")},
        {QStringLiteral("txt"), QStringLiteral("file-text")},
        {QStringLiteral("md"), QStringLiteral("file-text")},
        {QStringLiteral("rtf"), QStringLiteral("file-text")},
        {QStringLiteral("doc"), QStringLiteral("file-text")},
        {QStringLiteral("docx"), QStringLiteral("file-text")},
        {QStringLiteral("cpp"), QStringLiteral("file-code")},
        {QStringLiteral("h"), QStringLiteral("file-code")},
        {QStringLiteral("py"), QStringLiteral("file-code")},
        {QStringLiteral("js"), QStringLiteral("file-code")},
        {QStringLiteral("ts"), QStringLiteral("file-code")},
        {QStringLiteral("json"), QStringLiteral("file-code")},
        {QStringLiteral("cs"), QStringLiteral("file-code")},
        {QStringLiteral("html"), QStringLiteral("file-code")},
        {QStringLiteral("css"), QStringLiteral("file-code")},
        {QStringLiteral("sh"), QStringLiteral("file-code")},
    };
    return bySuffix.value(suffix, QStringLiteral("file"));
}

/// The model behind `index` when it is a FileTreeModel, for what it knows about every row at once.
const core::FileTreeModel *treeModel(const QModelIndex &index)
{
    return qobject_cast<const core::FileTreeModel *>(index.model());
}

} // namespace

QRect FileTreeDelegate::decideButtonRect(const QRect &rowRect, const QFont &font)
{
    const QFontMetrics metrics(font);
    const int padding = themeSpace(QStringLiteral("sm"));
    const int width = metrics.horizontalAdvance(core::L(QStringLiteral("changes.decideButton"))) + 2 * padding;
    const int height = std::min(rowRect.height() - 6, metrics.height() + themeSpace(QStringLiteral("xs")) * 2);
    return {rowRect.right() - kPadding - width, rowRect.center().y() - height / 2, width, height};
}

void FileTreeDelegate::setRepositoryRoot(const QString &root)
{
    if (root == m_root)
        return;
    m_root = root;
    m_thumbnails.clear();
}

QPixmap FileTreeDelegate::thumbnail(const QString &repoRelativePath, int size) const
{
    if (m_root.isEmpty() || !core::isPreviewableImagePath(repoRelativePath))
        return {};
    const QString key = repoRelativePath + QLatin1Char('|') + QString::number(size);
    const auto cached = m_thumbnails.constFind(key);
    if (cached != m_thumbnails.constEnd())
        return *cached;

    const QString absolute = core::PathUtils::absolutePath(m_root, repoRelativePath);
    const QFileInfo info(absolute);
    // A picture nobody would thumbnail anyway: a huge file would stall the list while it decodes.
    QPixmap scaled;
    if (info.isFile() && info.size() <= kMaxThumbnailBytes) {
        QImageReader reader(absolute);
        reader.setAutoTransform(true);
        const QSize source = reader.size();
        if (source.isValid()) {
            reader.setScaledSize(source.scaled(size, size, Qt::KeepAspectRatio));
            const QImage image = reader.read();
            if (!image.isNull())
                scaled = QPixmap::fromImage(image);
        }
    }
    // A failure is remembered too, so a file that cannot be read is not decoded on every repaint.
    m_thumbnails.insert(key, scaled);
    return scaled;
}

QString FileTreeDelegate::badgeText(core::ChangeKind kind)
{
    switch (kind) {
    case core::ChangeKind::New:
        return core::L(QStringLiteral("fileTree.new"));
    case core::ChangeKind::Modified:
        return core::L(QStringLiteral("fileTree.edited"));
    case core::ChangeKind::Deleted:
        return core::L(QStringLiteral("fileTree.deleted"));
    case core::ChangeKind::Renamed:
        return core::L(QStringLiteral("fileTree.renamed"));
    case core::ChangeKind::Conflicted:
        return core::L(QStringLiteral("fileTree.bothChanged"));
    }
    return {};
}

QString FileTreeDelegate::longDescription(core::ChangeKind kind)
{
    switch (kind) {
    case core::ChangeKind::New:
        return core::L(QStringLiteral("fileTree.newFile"));
    case core::ChangeKind::Modified:
        return core::L(QStringLiteral("fileTree.fileEdited"));
    case core::ChangeKind::Deleted:
        return core::L(QStringLiteral("fileTree.fileDeleted"));
    case core::ChangeKind::Renamed:
        return core::L(QStringLiteral("fileTree.fileRenamedMoved"));
    case core::ChangeKind::Conflicted:
        return core::L(QStringLiteral("fileTree.twoPeopleChangedSameFile"));
    }
    return {};
}

void FileTreeDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    const QWidget *widget = opt.widget;
    QStyle *style = widget ? widget->style() : QApplication::style();
    const Theme &theme = Theme::instance();
    const bool folder = isFolder(index);
    const bool selected = opt.state.testFlag(QStyle::State_Selected);
    const bool hovered = opt.state.testFlag(QStyle::State_MouseOver);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    // A file row is a card of its own, a couple of pixels from the next (docs/ui/05 §1c); a folder
    // row is a quiet heading on the page, not a card.
    const int gap = theme.size(QStringLiteral("rowGap"), 2);
    const QRect card = opt.rect.adjusted(0, gap / 2, 0, -(gap - gap / 2));
    if ((!folder && !m_plainRows) || selected || hovered) {
        CardStyle cardStyle;
        cardStyle.radiusToken = QStringLiteral("sm");
        cardStyle.fillToken = folder ? QStringLiteral("color.bg.hover") : QStringLiteral("color.bg.raised");
        cardStyle.selected = selected;
        cardStyle.hovered = hovered && !selected;
        paintCard(*painter, card, cardStyle);
    }

    // The checkbox comes from the style; the card above is the row's background and selection.
    opt.text.clear();
    opt.icon = QIcon();
    opt.state &= ~(QStyle::State_Selected | QStyle::State_MouseOver);
    if (!index.data(core::FileTreeModel::TickableRole).toBool())
        opt.state &= ~QStyle::State_Enabled;
    opt.backgroundBrush = Qt::NoBrush;
    style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);

    const QRect checkRect = style->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &opt, widget);
    const int left = (checkRect.isValid() && opt.features.testFlag(QStyleOptionViewItem::HasCheckIndicator)
                          ? checkRect.right()
                          : opt.rect.left())
                     + kPadding;
    QRect content(left, card.top() + 3, card.right() - kPadding - left, card.height() - 6);
    const QColor primary = theme.color(QStringLiteral("color.text.primary"));
    const QColor muted = theme.color(QStringLiteral("color.text.muted"));
    QString text = index.data(Qt::DisplayRole).toString();

    if (folder) {
        const int iconSize = theme.size(QStringLiteral("icon.sm"), 16);
        const QPixmap folderIcon = Icons::instance().pixmap(
            opt.state.testFlag(QStyle::State_Open) ? QStringLiteral("folder-open") : QStringLiteral("folder"),
            iconSize, muted);
        painter->drawPixmap(QRect(content.left(), content.center().y() - iconSize / 2, iconSize, iconSize), folderIcon);
        content.setLeft(content.left() + iconSize + kPadding);
        const QString count = QString::number(index.data(core::FileTreeModel::FileCountRole).toInt());
        const int countWidth = opt.fontMetrics.horizontalAdvance(count) + kPadding;
        painter->setPen(muted);
        painter->drawText(content, Qt::AlignVCenter | Qt::AlignRight, count);
        // "Characters/" quietly, "Belly" plainly: where it is, then which one (docs/ui/05 §1c).
        const QString normalized = QString(text).replace(QLatin1Char('\\'), QLatin1Char('/'));
        const int split = normalized.lastIndexOf(QLatin1Char('/'));
        const QString parent = split >= 0 ? normalized.left(split + 1) : QString();
        const QString leaf = split >= 0 ? normalized.mid(split + 1) : normalized;
        QRect textRect = content.adjusted(0, 0, -countWidth, 0);
        const int parentWidth = std::min(opt.fontMetrics.horizontalAdvance(parent), textRect.width() / 2);
        if (!parent.isEmpty()) {
            painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                              opt.fontMetrics.elidedText(parent, Qt::ElideLeft, parentWidth));
            textRect.setLeft(textRect.left() + parentWidth);
        }
        painter->setPen(primary);
        painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                          opt.fontMetrics.elidedText(leaf, Qt::ElideMiddle, textRect.width()));
    } else {
        const core::ChangeKind kind = kindOf(index);
        const bool marked = index.data(core::FileTreeModel::KindRole).isValid();
        // The kind of change as a shape in its colour; the word is in the tooltip and read out by a
        // screen reader, so colour is never the only cue (docs/07).
        const int glyph = theme.size(QStringLiteral("glyph"), 12) + 2;
        if (marked)
            paintStatusGlyph(*painter, QRectF(content.left(), content.center().y() - glyph / 2.0, glyph, glyph), kind);
        QRect textRect = content.adjusted(glyph + kPadding, 0, 0, 0);

        // What kind of file this is, so a folder of artwork does not read as a wall of identical
        // rows. The picture is drawn in the row's own text colour.
        const int iconSize = content.height() - 2;
        const QString path = index.data(core::FileTreeModel::PathRole).toString();
        const QRect iconRect(textRect.left(), content.top() + 1, iconSize, iconSize);
        const QPixmap picture = thumbnail(path, iconSize);
        if (!picture.isNull()) {
            // The picture itself beats any icon for telling one drawing from another.
            QRect fitted(QPoint(), picture.size().scaled(iconSize, iconSize, Qt::KeepAspectRatio));
            fitted.moveCenter(iconRect.center());
            painter->drawPixmap(fitted, picture);
        } else {
            painter->drawPixmap(iconRect, Icons::instance().pixmap(iconForPath(path), iconSize, muted));
        }
        textRect.setLeft(textRect.left() + iconSize + kPadding);

        // Kept alongside the project rather than inside its history: a mark, not only a colour.
        if (index.data(core::FileTreeModel::StoredSeparatelyRole).toBool()) {
            painter->drawPixmap(QRect(textRect.left(), content.top() + 1, iconSize, iconSize),
                                Icons::instance().pixmap(QStringLiteral("big-file"), iconSize,
                                                         themeColor(QStringLiteral("color.accent.base"))));
            textRect.setLeft(textRect.left() + iconSize + kPadding);
        }

        const core::FileTreeModel *model = treeModel(index);
        const QString owner = index.data(core::FileTreeModel::LockOwnerRole).toString();
        const bool conflicted = marked && kind == core::ChangeKind::Conflicted;
        if (!conflicted && model && model->hasLocks()) {
            const int column = theme.size(QStringLiteral("column.reserved"), 64);
            const QRect cell(textRect.right() - column, content.top(), column, content.height());
            textRect.setRight(cell.left() - kPadding);
            if (!owner.isEmpty()) {
                const bool mine = index.data(core::FileTreeModel::LockIsMineRole).toBool();
                const int avatar = theme.size(QStringLiteral("avatar.sm"), 20);
                int x = cell.left();
                painter->drawPixmap(QRect(x, cell.center().y() - glyph / 2, glyph, glyph),
                                    Icons::instance().pixmap(QStringLiteral("lock"), glyph,
                                                             themeColor(mine ? QStringLiteral("color.state.reservedMine")
                                                                             : QStringLiteral("color.state.reserved"))));
                x += glyph + themeSpace(QStringLiteral("xs"));
                if (!mine)
                    paintAvatar(*painter, QRectF(x, cell.center().y() - avatar / 2.0, avatar, avatar), owner, QString());
            }
        }

        if (conflicted) {
            const QRect button = decideButtonRect(card, opt.font);
            QStyleOptionButton buttonOption;
            buttonOption.rect = button;
            buttonOption.text = core::L(QStringLiteral("changes.decideButton"));
            buttonOption.state = QStyle::State_Enabled | QStyle::State_Raised;
            buttonOption.fontMetrics = opt.fontMetrics;
            style->drawControl(QStyle::CE_PushButton, &buttonOption, painter, widget);
            textRect.setRight(std::min(textRect.right(), button.left() - kPadding));
        } else if (model && model->hasSizes() && opt.rect.width() >= kSizeColumnMinRowWidth) {
            const int column = theme.size(QStringLiteral("column.size"), 96);
            const QRect cell(textRect.right() - column, content.top(), column, content.height());
            textRect.setRight(cell.left() - kPadding);
            const QVariant bytes = index.data(core::FileTreeModel::SizeRole);
            if (bytes.isValid()) {
                painter->setFont(themeFont(QStringLiteral("sm")));
                painter->setPen(muted);
                painter->drawText(cell, Qt::AlignVCenter | Qt::AlignRight,
                                  QLocale().formattedDataSize(bytes.toLongLong(), 1, QLocale::DataSizeTraditionalFormat));
                painter->setFont(opt.font);
            }
        }

        // The name brightly, its ending and any folder quietly, so the eye finds the name first
        // (docs/ui/01 principle 3).
        const QString normalized = QString(text).replace(QLatin1Char('\\'), QLatin1Char('/'));
        const int slash = normalized.lastIndexOf(QLatin1Char('/'));
        const QString folderPart = slash >= 0 ? normalized.left(slash + 1) : QString();
        const QString file = slash >= 0 ? normalized.mid(slash + 1) : normalized;
        const int dot = file.lastIndexOf(QLatin1Char('.'));
        const QString stem = dot > 0 ? file.left(dot) : file; // ".gitignore" keeps its whole name
        const QString ending = dot > 0 ? file.mid(dot) : QString();
        const int endingWidth = opt.fontMetrics.horizontalAdvance(ending);
        const int stemWidth = std::min(opt.fontMetrics.horizontalAdvance(stem), std::max(0, textRect.width() - endingWidth));
        painter->setPen(primary);
        painter->drawText(QRect(textRect.left(), textRect.top(), stemWidth, textRect.height()), Qt::AlignVCenter | Qt::AlignLeft,
                          opt.fontMetrics.elidedText(stem, Qt::ElideMiddle, stemWidth));
        painter->setPen(muted);
        int after = textRect.left() + stemWidth;
        painter->drawText(QRect(after, textRect.top(), endingWidth + 1, textRect.height()), Qt::AlignVCenter | Qt::AlignLeft, ending);
        after += endingWidth + kPadding;
        if (conflicted && after < textRect.right()) {
            painter->setFont(themeFont(QStringLiteral("sm")));
            const QFontMetrics small(painter->font());
            const QString note = core::L(QStringLiteral("changes.decideNote"));
            painter->drawText(QRect(after, textRect.top(), textRect.right() - after, textRect.height()), Qt::AlignVCenter | Qt::AlignLeft,
                              small.elidedText(note, Qt::ElideRight, textRect.right() - after));
            after = textRect.right();
        }
        if (!folderPart.isEmpty() && after < textRect.right()) {
            painter->setFont(themeFont(QStringLiteral("sm")));
            const QFontMetrics small(painter->font());
            painter->drawText(QRect(after, textRect.top(), textRect.right() - after, textRect.height()), Qt::AlignVCenter | Qt::AlignLeft,
                              small.elidedText(folderPart, Qt::ElideLeft, textRect.right() - after));
        }
    }
    painter->restore();
}

QSize FileTreeDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QSize size = QStyledItemDelegate::sizeHint(option, index);
    const Theme &theme = Theme::instance();
    const QString token = isFolder(index) ? QStringLiteral("row.group") : QStringLiteral("row.file");
    size.setHeight(std::max(size.height(), theme.rowHeight(token, option.font, 6))
                   + theme.size(QStringLiteral("rowGap"), 2));
    return size;
}

bool FileTreeDelegate::editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option,
                                   const QModelIndex &index)
{
    const bool release = event->type() == QEvent::MouseButtonRelease;
    if ((release || event->type() == QEvent::MouseButtonPress) && index.isValid() && !isFolder(index)
        && kindOf(index) == core::ChangeKind::Conflicted) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        const int gap = Theme::instance().size(QStringLiteral("rowGap"), 2);
        const QRect card = option.rect.adjusted(0, gap / 2, 0, -(gap - gap / 2));
        const QRect button = decideButtonRect(card, option.font);
        if (mouse->button() == Qt::LeftButton && button.contains(mouse->position().toPoint())) {
            const auto *view = qobject_cast<const QAbstractItemView *>(option.widget);
            if (release && view)
                emit decideRequested(index, view->viewport()->mapToGlobal(button.bottomLeft()));
            return true;
        }
    }
    return QStyledItemDelegate::editorEvent(event, model, option, index);
}

bool FileTreeDelegate::helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option,
                                 const QModelIndex &index)
{
    if (event->type() != QEvent::ToolTip || !index.isValid() || isFolder(index))
        return QStyledItemDelegate::helpEvent(event, view, option, index);

    QString tip = index.data(Qt::ToolTipRole).toString();
    if (index.data(core::FileTreeModel::KindRole).isValid())
        tip += QLatin1Char('\n') + longDescription(kindOf(index));
    const QString lockOwner = index.data(core::FileTreeModel::LockOwnerRole).toString();
    if (!lockOwner.isEmpty()) {
        tip += QLatin1Char('\n');
        tip += index.data(core::FileTreeModel::LockIsMineRole).toBool()
            ? core::L(QStringLiteral("fileTree.reservedFileNobodyElseChangeUntil"))
            : core::L(QStringLiteral("fileTree.personReservedFileChangesCantSaved"), {{QStringLiteral("person"), lockOwner}});
    }
    QToolTip::showText(event->globalPos(), tip, view);
    return true;
}

} // namespace gitease::ui
