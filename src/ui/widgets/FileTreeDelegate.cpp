#include "ui/components/HoverFader.h"
#include "ui/widgets/FileTreeDelegate.h"
#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "core/i18n/Localization.h"
#include "ui/theme/Theme.h"
#include "ui/theme/ThemeDraft.h"
#include "ui/widgets/TimelineDelegate.h"

#include "core/fs/PathUtils.h"
#include "core/model/FileBadges.h"
#include "core/model/FileTreeModel.h"
#include "core/model/People.h"
#include "core/parsing/DiffParser.h"
#include "core/preview/FileKinds.h"
#include "ui/preview/ThumbnailService.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCursor>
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

/// Below this row width the Size column is left out, so the name keeps its room. The row is what
/// the delegate can measure; 420 px of row is about the 640 px of workspace docs/ui/05 §1c names.
constexpr int kSizeColumnMinRowWidth = 420;
/// Rows narrower than these leave out the Changed and Location columns, so names keep their room.
constexpr int kModifiedColumnMinRowWidth = 520;
constexpr int kLocationColumnMinRowWidth = 760;

core::ChangeKind kindOf(const QModelIndex &index)
{
    return core::ChangeKind(index.data(core::FileTreeModel::KindRole).toInt());
}

bool isFolder(const QModelIndex &index)
{
    return index.data(core::FileTreeModel::IsFolderRole).toBool();
}

/// The model behind `index` when it is a FileTreeModel, for what it knows about every row at once.
const core::FileTreeModel *treeModel(const QModelIndex &index)
{
    return qobject_cast<const core::FileTreeModel *>(index.model());
}

} // namespace

core::FileFacts FileTreeDelegate::factsOf(const QModelIndex &index)
{
    core::FileFacts facts;
    facts.noteCount = index.data(core::FileTreeModel::NoteCountRole).toInt();
    facts.lockOwner = index.data(core::FileTreeModel::LockOwnerRole).toString();
    facts.lockIsMine = index.data(core::FileTreeModel::LockIsMineRole).toBool();
    facts.storedSeparately = index.data(core::FileTreeModel::StoredSeparatelyRole).toBool();
    facts.otherVersion = index.data(core::FileTreeModel::OtherVersionRole).toString();
    facts.otherVersionColor = index.data(core::FileTreeModel::OtherVersionColorRole).toInt();
    return facts;
}

int FileTreeDelegate::namePillWidth(const QString &name)
{
    const int padding = themeSpace(QStringLiteral("xs"));
    return std::min(fittingWidth(themeFont(QStringLiteral("sm")), name) + 2 * padding,
                    Theme::instance().size(QStringLiteral("column.size"), 96));
}

int FileTreeDelegate::badgeRowWidth(const QList<core::FileBadge> &badges)
{
    const Theme &theme = Theme::instance();
    const int glyph = theme.size(QStringLiteral("glyph"), 12) + 2;
    const int gap = themeSpace(QStringLiteral("xs"));
    const QFont small = themeFont(QStringLiteral("sm"));
    int width = 0;
    for (const core::FileBadge &badge : badges) {
        width += glyph;
        if (badge.kind == core::FileBadge::Kind::Notes)
            width += 2 + fittingWidth(small, QString::number(badge.count));
        else if (badge.kind == core::FileBadge::Kind::Reserved && !badge.mine)
            width += gap + namePillWidth(badge.person);
        else if (badge.kind == core::FileBadge::Kind::OtherVersion)
            width += gap + namePillWidth(badge.version);
        width += gap;
    }
    return std::max(0, width - gap);
}

void FileTreeDelegate::paintBadges(QPainter &painter, const QRect &rect, const QList<core::FileBadge> &badges)
{
    const Theme &theme = Theme::instance();
    const int glyph = theme.size(QStringLiteral("glyph"), 12) + 2;
    const int gap = themeSpace(QStringLiteral("xs"));
    const QFont small = themeFont(QStringLiteral("sm"));
    const int top = rect.center().y() - glyph / 2;
    int x = rect.left();
    for (const core::FileBadge &badge : badges) {
        switch (badge.kind) {
        case core::FileBadge::Kind::Notes: {
            const QColor color = theme.color(QStringLiteral("color.state.note"));
            painter.drawPixmap(QRect(x, top, glyph, glyph), Icons::instance().pixmap(QStringLiteral("note"), glyph, color));
            x += glyph + 2;
            const QString count = QString::number(badge.count);
            const int countWidth = fittingWidth(small, count);
            painter.setFont(small);
            painter.setPen(color);
            painter.drawText(QRect(x, rect.top(), countWidth, rect.height()), Qt::AlignVCenter | Qt::AlignLeft, count);
            x += countWidth;
            break;
        }
        case core::FileBadge::Kind::Reserved: {
            const QColor personal = theme.avatarColor(core::People::avatarIndex(QString(), badge.person, theme.avatarColorCount()));
            painter.drawPixmap(QRect(x, top, glyph, glyph),
                               Icons::instance().pixmap(QStringLiteral("lock"), glyph,
                                                        badge.mine ? theme.color(QStringLiteral("color.state.reservedMine")) : personal));
            x += glyph;
            if (!badge.mine) {
                x += gap;
                const int pillWidth = namePillWidth(badge.person);
                const int pillHeight = QFontMetrics(small).height();
                const QRectF pill(x, rect.center().y() - pillHeight / 2.0, pillWidth, pillHeight);
                painter.save();
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                painter.setBrush(personal);
                const qreal corner = theme.radius(QStringLiteral("sm"));
                painter.drawRoundedRect(pill, corner, corner);
                painter.setFont(small);
                painter.setPen(theme.color(QStringLiteral("color.onAvatar")));
                painter.drawText(pill, Qt::AlignCenter, QFontMetrics(small).elidedText(badge.person, Qt::ElideRight,
                                                                                     pillWidth - 2 * themeSpace(QStringLiteral("xs"))));
                painter.restore();
                x += pillWidth;
            }
            break;
        }
        case core::FileBadge::Kind::OtherVersion: {
            // The other version's own colour, as in the versions menu and the rail (docs/17 TA-5).
            const QColor color = TimelineDelegate::laneColor(badge.colorIndex);
            painter.drawPixmap(QRect(x, top, glyph, glyph), Icons::instance().pixmap(QStringLiteral("version"), glyph, color));
            x += glyph + gap;
            const int pillWidth = namePillWidth(badge.version);
            const int pillHeight = QFontMetrics(small).height();
            const QRectF pill(x, rect.center().y() - pillHeight / 2.0, pillWidth, pillHeight);
            const QColor dark = theme.color(QStringLiteral("color.onVersionDark"));
            const QColor light = theme.color(QStringLiteral("color.onVersionLight"));
            painter.save();
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            painter.setBrush(color);
            const qreal corner = theme.radius(QStringLiteral("sm"));
            painter.drawRoundedRect(pill, corner, corner);
            painter.setFont(small);
            painter.setPen(ThemeDraft::contrast(dark, color) >= ThemeDraft::contrast(light, color) ? dark : light);
            painter.drawText(pill, Qt::AlignCenter, QFontMetrics(small).elidedText(badge.version, Qt::ElideRight,
                                                                                 pillWidth - 2 * themeSpace(QStringLiteral("xs"))));
            painter.restore();
            x += pillWidth;
            break;
        }
        case core::FileBadge::Kind::StoredSeparately:
            painter.drawPixmap(QRect(x, top, glyph, glyph),
                               Icons::instance().pixmap(QStringLiteral("big-file"), glyph, theme.color(QStringLiteral("color.accent.base"))));
            x += glyph;
            break;
        }
        x += gap;
    }
}

FileTreeDelegate::Columns FileTreeDelegate::columnsFor(const QRect &rowRect, const core::FileTreeModel *model)
{
    Columns columns;
    if (!model)
        return columns;
    const Theme &theme = Theme::instance();
    const int right = rowRect.right() - kPadding - 1;
    int edge = right;
    if (model->hasSizes() && rowRect.width() >= kSizeColumnMinRowWidth) {
        columns.sizeRight = right;
        columns.sizeLeft = right - theme.size(QStringLiteral("column.size"), 96);
        edge = columns.sizeLeft - kPadding;
    }
    if (model->hasModifiedTimes() && rowRect.width() >= kModifiedColumnMinRowWidth) {
        columns.modifiedRight = edge;
        columns.modifiedLeft = edge - theme.size(QStringLiteral("column.modified"), 132);
        edge = columns.modifiedLeft - kPadding;
    }
    if (model->grouping() != core::FileTreeModel::Grouping::Folders && rowRect.width() >= kLocationColumnMinRowWidth) {
        columns.locationRight = edge;
        columns.locationLeft = edge - theme.size(QStringLiteral("column.location"), 200);
        edge = columns.locationLeft - kPadding;
    }
    if (model->reservingOffered()) {
        const int gap = themeSpace(QStringLiteral("xs"));
        const int glyph = theme.size(QStringLiteral("glyph"), 12);
        const int width = std::max(fittingWidth(themeFont(QStringLiteral("sm")), core::L(QStringLiteral("files.column.reserved"))), glyph + 2)
            + glyph + 3 * gap;
        columns.reservedRight = edge;
        columns.reservedLeft = columns.reservedRight - width;
    }
    return columns;
}

QRect FileTreeDelegate::lockRect(const QRect &rowRect, const QModelIndex &index)
{
    if (!index.isValid() || isFolder(index) || !index.data(core::FileTreeModel::ReservableRole).toBool())
        return {};
    const Columns columns = columnsFor(rowRect, treeModel(index));
    if (!columns.hasReserved())
        return {};
    const int side = Theme::instance().size(QStringLiteral("glyph"), 12) + 2 + 2 * themeSpace(QStringLiteral("xs"));
    return {columns.reservedLeft, rowRect.center().y() - side / 2, side, side};
}

void FileTreeDelegate::paintLock(QPainter &painter, const QRect &slot, const QModelIndex &index, bool rowHovered, bool slotHovered)
{
    const Theme &theme = Theme::instance();
    const QString owner = index.data(core::FileTreeModel::LockOwnerRole).toString();
    const bool mine = index.data(core::FileTreeModel::LockIsMineRole).toBool();
    if ((owner.isEmpty() || mine) && slotHovered) {
        painter.save();
        painter.setPen(Qt::NoPen);
        painter.setBrush(theme.color(QStringLiteral("color.bg.hover")));
        const qreal corner = theme.radius(QStringLiteral("sm"));
        painter.drawRoundedRect(QRectF(slot), corner, corner);
        painter.restore();
    }
    QColor ink;
    if (owner.isEmpty())
        ink = theme.color(rowHovered ? QStringLiteral("color.text.primary") : QStringLiteral("color.text.muted"));
    else if (mine)
        ink = theme.color(QStringLiteral("color.state.reservedMine"));
    else
        ink = theme.avatarColor(core::People::avatarIndex(QString(), owner, theme.avatarColorCount()));
    const int glyph = theme.size(QStringLiteral("glyph"), 12) + 2;
    const QRect icon(slot.center().x() - glyph / 2, slot.center().y() - glyph / 2, glyph, glyph);
    painter.drawPixmap(icon, Icons::instance().pixmap(owner.isEmpty() ? QStringLiteral("unlock") : QStringLiteral("lock"), glyph, ink));
}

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
}

QPixmap FileTreeDelegate::thumbnail(const QString &repoRelativePath, int size) const
{
    if (m_root.isEmpty())
        return {};
    if (!core::mayHaveThumbnail(repoRelativePath))
        return {};
    ThumbnailService &service = ThumbnailService::instance();
    if (!m_listening) {
        m_listening = true;
        connect(&service, &ThumbnailService::ready, this, [this] {
            if (auto *view = qobject_cast<QAbstractItemView *>(parent()))
                view->viewport()->update();
        });
    }
    const qreal ratio = qApp->devicePixelRatio();
    QPixmap picture = service.thumbnail(core::PathUtils::absolutePath(m_root, repoRelativePath), int(size * ratio));
    picture.setDevicePixelRatio(ratio);
    return picture;
}

QString FileTreeDelegate::iconFor(const QString &repoRelativePath) const
{
    if (m_root.isEmpty() || !core::isUnrealAsset(repoRelativePath))
        return fileKindIcon(repoRelativePath);
    return unrealKindIcon(ThumbnailService::instance().unrealKind(core::PathUtils::absolutePath(m_root, repoRelativePath)));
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
    case core::ChangeKind::LeftOut:
        return core::L(QStringLiteral("fileTree.leftOut"));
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
    case core::ChangeKind::LeftOut:
        return core::L(QStringLiteral("fileTree.leftOutLong"));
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

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    // A file row is a card of its own (docs/ui/05 §1c); a folder row is a quiet heading on the page.
    const QRect card = paintRowBackground(*painter, opt, folder || m_plainRows ? RowSurface::Heading : RowSurface::Card,
                                          folder ? QStringLiteral("color.bg.hover") : QStringLiteral("color.bg.raised"));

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
        const QString groupIcon = index.data(core::FileTreeModel::GroupIconRole).toString();
        const QPixmap folderIcon = Icons::instance().pixmap(
            !groupIcon.isEmpty() ? groupIcon
            : opt.state.testFlag(QStyle::State_Open) ? QStringLiteral("folder-open") : QStringLiteral("folder"),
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
        QRect textRect = content.adjusted(marked ? glyph + kPadding : 0, 0, 0, 0);

        // What kind of file this is, so a folder of artwork does not read as a wall of identical
        // rows. The picture is drawn in the row's own text colour.
        const int iconSize = content.height() - 2;
        const QString path = index.data(core::FileTreeModel::PathRole).toString();
        const QRect iconRect(textRect.left(), content.top() + 1, iconSize, iconSize);
        const QPixmap picture = thumbnail(path, iconSize);
        const core::FileFacts facts = factsOf(index);
        // A row the project leaves out reads quieter than the changes around it.
        const bool leftOut = marked && kind == core::ChangeKind::LeftOut;
        const bool decayed = core::looksDecayed(facts) || leftOut;
        if (decayed)
            painter->setOpacity(theme.alpha(QStringLiteral("alpha.notGotYet"), 0.55));
        if (index.data(core::FileTreeModel::LeftOutFolderRole).toBool()) {
            painter->drawPixmap(iconRect, Icons::instance().pixmap(QStringLiteral("folder"), iconSize, muted));
        } else if (!picture.isNull()) {
            // The picture itself beats any icon for telling one drawing from another.
            QRect fitted(QPoint(), picture.size().scaled(iconSize, iconSize, Qt::KeepAspectRatio));
            fitted.moveCenter(iconRect.center());
            painter->drawPixmap(fitted, picture);
        } else {
            const QString icon = iconFor(path);
            painter->drawPixmap(iconRect, Icons::instance().pixmap(icon, iconSize, kindColorToken(icon)));
        }
        painter->setOpacity(1.0);
        textRect.setLeft(textRect.left() + iconSize + kPadding);

        const core::FileTreeModel *model = treeModel(index);
        const bool conflicted = marked && kind == core::ChangeKind::Conflicted;
        const Columns columns = columnsFor(card, model);

        if (conflicted) {
            const QRect button = decideButtonRect(card, opt.font);
            QStyleOptionButton buttonOption;
            buttonOption.rect = button;
            buttonOption.text = core::L(QStringLiteral("changes.decideButton"));
            buttonOption.state = QStyle::State_Enabled | QStyle::State_Raised;
            buttonOption.fontMetrics = opt.fontMetrics;
            style->drawControl(QStyle::CE_PushButton, &buttonOption, painter, widget);
            textRect.setRight(std::min(textRect.right(), button.left() - kPadding));
        } else if (columns.hasSize()) {
            const QRect cell(columns.sizeLeft, content.top(), columns.sizeRight - columns.sizeLeft, content.height());
            textRect.setRight(std::min(textRect.right(), cell.left() - kPadding));
            const QVariant bytes = index.data(core::FileTreeModel::SizeRole);
            if (bytes.isValid()) {
                painter->setFont(themeFont(QStringLiteral("sm")));
                painter->setPen(muted);
                painter->drawText(cell, Qt::AlignVCenter | Qt::AlignRight,
                                  QLocale().formattedDataSize(bytes.toLongLong(), 1, QLocale::DataSizeTraditionalFormat));
                painter->setFont(opt.font);
            }
        }

        if (!conflicted && columns.hasModified()) {
            const QRect cell(columns.modifiedLeft, content.top(), columns.modifiedRight - columns.modifiedLeft, content.height());
            textRect.setRight(std::min(textRect.right(), cell.left() - kPadding));
            const QDateTime changed = index.data(core::FileTreeModel::ModifiedRole).toDateTime();
            if (changed.isValid()) {
                painter->setFont(themeFont(QStringLiteral("sm")));
                painter->setPen(muted);
                painter->drawText(cell, Qt::AlignVCenter | Qt::AlignLeft,
                                  painter->fontMetrics().elidedText(QLocale().toString(changed, QLocale::ShortFormat), Qt::ElideRight, cell.width()));
                painter->setFont(opt.font);
            }
        }
        if (!conflicted && columns.hasLocation()) {
            const QRect cell(columns.locationLeft, content.top(), columns.locationRight - columns.locationLeft, content.height());
            textRect.setRight(std::min(textRect.right(), cell.left() - kPadding));
            const QString filePath = index.data(core::FileTreeModel::PathRole).toString();
            const QString folderPath = filePath.contains(QLatin1Char('/')) ? core::PathUtils::displayPath(filePath.section(QLatin1Char('/'), 0, -2)) : QString();
            painter->setFont(themeFont(QStringLiteral("sm")));
            painter->setPen(muted);
            painter->drawText(cell, Qt::AlignVCenter | Qt::AlignLeft, painter->fontMetrics().elidedText(folderPath, Qt::ElideMiddle, cell.width()));
            painter->setFont(opt.font);
        }

        const QRect lock = conflicted ? QRect() : lockRect(card, index);
        if (columns.hasReserved() && !conflicted)
            textRect.setRight(std::min(textRect.right(), columns.reservedLeft - kPadding));
        if (!lock.isEmpty()) {
            const auto *view = qobject_cast<const QAbstractItemView *>(widget);
            const bool slotHovered = view && lock.contains(view->viewport()->mapFromGlobal(QCursor::pos()));
            paintLock(*painter, lock, index, option.state.testFlag(QStyle::State_MouseOver), slotHovered);
        }

        // The name brightly, its ending and any folder quietly, so the eye finds the name first
        // (docs/ui/01 principle 3).
        const QString normalized = QString(text).replace(QLatin1Char('\\'), QLatin1Char('/'));
        const int slash = normalized.lastIndexOf(QLatin1Char('/'));
        const QString folderPart = slash >= 0 && !columns.hasLocation() ? normalized.left(slash + 1) : QString();
        const QString file = slash >= 0 ? normalized.mid(slash + 1) : normalized;
        const int dot = file.lastIndexOf(QLatin1Char('.'));
        const QString stem = dot > 0 ? file.left(dot) : file; // ".gitignore" keeps its whole name
        const QString ending = dot > 0 ? file.mid(dot) : QString();
        const int endingWidth = fittingWidth(opt.font, ending);
        QList<core::FileBadge> badges = core::badgesFor(facts);
        if (!lock.isEmpty())
            badges.removeIf([](const core::FileBadge &badge) { return badge.kind == core::FileBadge::Kind::Reserved && badge.mine; });
        const int badgesWidth = badgeRowWidth(badges);
        const int stemWidth = std::min(fittingWidth(opt.font, stem),
                                       std::max(0, textRect.width() - endingWidth - (badges.isEmpty() ? 0 : badgesWidth + kPadding)));
        painter->setPen(decayed ? muted : primary);
        painter->drawText(QRect(textRect.left(), textRect.top(), stemWidth, textRect.height()), Qt::AlignVCenter | Qt::AlignLeft,
                          opt.fontMetrics.elidedText(stem, Qt::ElideMiddle, stemWidth));
        painter->setPen(muted);
        int after = textRect.left() + stemWidth;
        painter->drawText(QRect(after, textRect.top(), endingWidth + 1, textRect.height()), Qt::AlignVCenter | Qt::AlignLeft, ending);
        after += endingWidth + kPadding;
        if (!badges.isEmpty()) {
            paintBadges(*painter, QRect(after, content.top(), badgesWidth, content.height()), badges);
            painter->setFont(opt.font);
            painter->setPen(muted);
            after += badgesWidth + kPadding;
        }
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
    if ((release || event->type() == QEvent::MouseButtonPress) && index.isValid()) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        const QRect lock = lockRect(cardRect(option), index);
        if (mouse->button() == Qt::LeftButton && lock.contains(mouse->position().toPoint())) {
            const QString owner = index.data(core::FileTreeModel::LockOwnerRole).toString();
            if (release) {
                markControlClick(option);
                if (owner.isEmpty() || index.data(core::FileTreeModel::LockIsMineRole).toBool())
                    emit reserveRequested(index.data(core::FileTreeModel::PathRole).toString());
            }
            return true;
        }
    }
    if ((release || event->type() == QEvent::MouseButtonPress) && index.isValid() && !isFolder(index)
        && kindOf(index) == core::ChangeKind::Conflicted) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        const QRect button = decideButtonRect(cardRect(option), option.font);
        if (mouse->button() == Qt::LeftButton && button.contains(mouse->position().toPoint())) {
            const auto *view = qobject_cast<const QAbstractItemView *>(option.widget);
            if (release && view) {
                markControlClick(option);
                emit decideRequested(index, view->viewport()->mapToGlobal(button.bottomLeft()));
            }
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

    if (const QRect lock = lockRect(cardRect(option), index); lock.contains(event->pos())) {
        const QString owner = index.data(core::FileTreeModel::LockOwnerRole).toString();
        const QString name = core::PathUtils::displayPath(index.data(core::FileTreeModel::PathRole).toString());
        const QString lockTip = owner.isEmpty() ? core::L(QStringLiteral("fileTree.lockReserve"), {{QStringLiteral("name"), name}})
            : index.data(core::FileTreeModel::LockIsMineRole).toBool()
                ? core::L(QStringLiteral("fileTree.lockGiveBack"), {{QStringLiteral("name"), name}})
                : core::L(QStringLiteral("fileTree.lockTheirs"), {{QStringLiteral("person"), owner}, {QStringLiteral("name"), name}});
        QToolTip::showText(event->globalPos(), lockTip, view);
        return true;
    }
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
    if (index.data(core::FileTreeModel::NoteCountRole).toInt() > 0)
        tip += QLatin1Char('\n') + core::Ln(QStringLiteral("fileTree.notesHint"), index.data(core::FileTreeModel::NoteCountRole).toInt(),
                                             {{QStringLiteral("count"), index.data(core::FileTreeModel::NoteCountRole).toInt()}});
    if (index.data(core::FileTreeModel::StoredSeparatelyRole).toBool())
        tip += QLatin1Char('\n') + core::L(QStringLiteral("fileTree.storedAlongsideTip"));
    if (const QString other = index.data(core::FileTreeModel::OtherVersionTipRole).toString(); !other.isEmpty())
        tip += QLatin1Char('\n') + other;
    QToolTip::showText(event->globalPos(), tip, view);
    return true;
}

} // namespace gitease::ui
