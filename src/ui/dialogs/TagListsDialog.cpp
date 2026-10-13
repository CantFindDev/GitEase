#include "ui/dialogs/TagListsDialog.h"

#include "core/i18n/Localization.h"
#include "core/local/ProjectConfig.h"
#include "ui/TagLook.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/TagPicker.h"

#include <algorithm>
#include <QApplication>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// A rounded square of `color`, the colour button's face.
QIcon colorFace(const QColor &color)
{
    const int size = Theme::instance().size(QStringLiteral("icon.sm"), 16);
    const qreal ratio = qApp->devicePixelRatio();
    QPixmap pixmap(QSize(size, size) * ratio);
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawRoundedRect(QRectF(1, 1, size - 2, size - 2), 4, 4);
    return QIcon(pixmap);
}

/// A muted explanation under a heading.
QLabel *explanation(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

} // namespace

TagListsDialog::TagListsDialog(Scope scope, List list, const QList<core::SnapshotTag> &conventions, const QList<core::TagDefinition> &tags,
                               QWidget *parent)
    : QDialog(parent)
    , m_conventionRows(new QVBoxLayout)
    , m_tagRows(new QVBoxLayout)
{
    const bool central = scope == Scope::Central;
    const bool conventionList = list == List::Conventions;
    if (conventionList)
        setWindowTitle(core::L(central ? QStringLiteral("tagEditor.centralConventionsTitle") : QStringLiteral("tagEditor.projectConventionsTitle")));
    else
        setWindowTitle(core::L(central ? QStringLiteral("tagEditor.centralTagsTitle") : QStringLiteral("tagEditor.projectTagsTitle")));
    setMinimumWidth(520);
    for (const core::SnapshotTag &convention : conventions)
        m_conventions.append({convention.id, convention.id, convention.color, convention.colorToken});
    for (const core::TagDefinition &tag : tags)
        m_tags.append({tag.id, tag.name, tag.color, {}});

    // The list being edited; the other one is only carried along.
    QScrollArea *page = nullptr;
    const auto addPage = [this, &page](const QString &intro, QVBoxLayout *rows, QList<Entry> &entries, bool words) {
        auto *body = new QWidget;
        auto *layout = new QVBoxLayout(body);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(themeSpace(QStringLiteral("sm")));
        layout->addWidget(explanation(intro, body));
        rows->setSpacing(themeSpace(QStringLiteral("xs")));
        layout->addLayout(rows);
        auto *add = new QPushButton(themeIcon(QStringLiteral("new-version")), core::L(QStringLiteral("tagEditor.add")), body);
        add->setFlat(true);
        add->setAutoDefault(false);
        add->setCursor(Qt::PointingHandCursor);
        connect(add, &QPushButton::clicked, this, [this, rows, &entries, words] {
            const QStringList &keys = core::SnapshotTags::paletteKeys();
            entries.append({QString(), QString(), keys.at(int(entries.size() % keys.size())), {}});
            refill(rows, entries, words);
            if (QLayoutItem *last = rows->itemAt(rows->count() - 1); last && last->layout()) {
                for (int i = 0; i < last->layout()->count(); ++i) {
                    if (auto *field = qobject_cast<QLineEdit *>(last->layout()->itemAt(i)->widget()))
                        field->setFocus();
                }
            }
        });
        layout->addWidget(add, 0, Qt::AlignLeft);
        layout->addStretch(1);
        refill(rows, entries, words);
        auto *scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(body);
        page = scroll;
    };
    if (conventionList)
        addPage(core::L(QStringLiteral("tagEditor.conventionsIntro")), m_conventionRows, m_conventions, true);
    else
        addPage(core::L(QStringLiteral("tagEditor.tagsIntro")), m_tagRows, m_tags, false);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(core::L(QStringLiteral("tagEditor.save")));
    buttons->button(QDialogButtonBox::Cancel)->setText(core::L(QStringLiteral("tagEditor.cancel")));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *outer = new QVBoxLayout(this);
    outer->setSpacing(themeSpace(QStringLiteral("md")));
    outer->addWidget(explanation(core::L(central ? QStringLiteral("tagEditor.centralIntro") : QStringLiteral("tagEditor.projectIntro")), this));
    outer->addWidget(page, 1);
    outer->addWidget(buttons);
    resize(560, 640);
}

void TagListsDialog::refill(QVBoxLayout *into, QList<Entry> &entries, bool words)
{
    while (QLayoutItem *item = into->takeAt(0)) {
        if (QLayout *row = item->layout()) {
            while (QLayoutItem *part = row->takeAt(0)) {
                if (QWidget *widget = part->widget())
                    widget->deleteLater();
                delete part;
            }
        }
        delete item;
    }
    for (qsizetype i = 0; i < entries.size(); ++i) {
        const Entry &entry = entries.at(i);
        auto *row = new QHBoxLayout;
        row->setSpacing(themeSpace(QStringLiteral("sm")));

        auto *color = new QToolButton(this);
        color->setAutoRaise(true);
        color->setCursor(Qt::PointingHandCursor);
        const QColor shown = entry.color.isEmpty() && !entry.colorToken.isEmpty() ? themeColor(entry.colorToken) : TagLook::resolve(entry.color);
        color->setIcon(colorFace(shown));
        color->setToolTip(core::L(QStringLiteral("tagEditor.colourHint")));
        color->setAccessibleName(core::L(QStringLiteral("tagEditor.colour")));
        connect(color, &QToolButton::clicked, this, [this, color, into, &entries, i, words] {
            QMenu menu(this);
            addColorChoices(&menu, entries.at(i).color, this, [this, into, &entries, i, words](const QString &chosen) {
                if (i < entries.size()) {
                    entries[i].color = chosen;
                    refill(into, entries, words);
                }
            });
            menu.exec(color->mapToGlobal(QPoint(0, color->height())));
        });

        auto *name = new QLineEdit(entry.name, this);
        name->setPlaceholderText(core::L(words ? QStringLiteral("tagEditor.wordPlaceholder") : QStringLiteral("tagEditor.namePlaceholder")));
        connect(name, &QLineEdit::textEdited, this, [&entries, i](const QString &text) {
            if (i < entries.size())
                entries[i].name = text;
        });

        auto *remove = new IconButton(QStringLiteral("close"), core::L(QStringLiteral("tagEditor.delete")), this);
        connect(remove, &QToolButton::clicked, this, [this, into, &entries, i, words] {
            if (i < entries.size()) {
                entries.removeAt(i);
                refill(into, entries, words);
            }
        });

        row->addWidget(color);
        row->addWidget(name, 1);
        row->addWidget(remove);
        into->addLayout(row);
    }
}

QList<core::SnapshotTag> TagListsDialog::conventions() const
{
    QList<core::SnapshotTag> list;
    QStringList seen;
    for (const Entry &entry : m_conventions) {
        const QString word = core::ProjectConfig::conventionWordFor(entry.name);
        const bool listed = std::any_of(seen.cbegin(), seen.cend(), [&word](const QString &other) { return core::SnapshotTags::sameWord(other, word); });
        if (word.isEmpty() || listed)
            continue;
        seen.append(word);
        const core::SnapshotTag *known = core::SnapshotTags::find(word);
        const QString token = known ? known->colorToken : QString();
        list.append({word, token, {}, entry.color.isEmpty() && token.isEmpty() ? QStringLiteral("grey") : entry.color});
    }
    return list;
}

QList<core::TagDefinition> TagListsDialog::tags() const
{
    QList<core::TagDefinition> list;
    QStringList seen;
    for (const Entry &entry : m_tags) {
        const QString name = entry.name.trimmed();
        QString id = entry.id.isEmpty() ? core::ProjectConfig::tagIdFor(name) : entry.id;
        if (name.isEmpty() || id.isEmpty() || seen.contains(id))
            continue;
        seen.append(id);
        list.append({id, name, entry.color.isEmpty() ? QStringLiteral("grey") : entry.color});
    }
    return list;
}

} // namespace gitease::ui
