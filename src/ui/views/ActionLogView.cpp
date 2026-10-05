#include "ui/views/ActionLogView.h"

#include "core/i18n/Localization.h"
#include "core/local/ActionLog.h"
#include "core/service/RepositoryState.h"
#include "ui/components/Labels.h"
#include "ui/components/Paint.h"
#include "ui/components/RowDelegateBase.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QListWidget>
#include <QLocale>
#include <QPainter>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

constexpr int kSubtitleRole = Qt::UserRole;
constexpr int kResultRole = Qt::UserRole + 1;
constexpr int kSucceededRole = Qt::UserRole + 2;

/// When an action happened, short: the time today, otherwise the date and time.
QString whenText(const QDateTime &when)
{
    const QLocale locale;
    if (when.date() == QDate::currentDate())
        return locale.toString(when.time(), QLocale::ShortFormat);
    return locale.toString(when, QLocale::ShortFormat);
}

/// The first characters of a snapshot id, as Advanced mode shows them.
QString shortId(const QString &id)
{
    return id.left(8);
}

/// The line under an action's name: when, on which version, and what it kept safe.
QString subtitleText(const core::ActionRecord &record)
{
    QStringList parts{whenText(record.when)};
    if (!record.version.isEmpty())
        parts.append(core::L(QStringLiteral("actionLog.version"), {{QStringLiteral("version"), record.version}}));
    if (!record.backups.isEmpty())
        parts.append(core::Ln(QStringLiteral("actionLog.kept"), static_cast<int>(record.backups.size())));
    return parts.join(QStringLiteral(" · "));
}

/// The hover text: the full date and the snapshots the action moved between.
QString detailText(const core::ActionRecord &record)
{
    QStringList lines{QLocale().toString(record.when, QLocale::LongFormat)};
    if (!record.before.isEmpty() && record.before != record.after) {
        lines.append(core::L(QStringLiteral("actionLog.moved"), {{QStringLiteral("before"), shortId(record.before)},
                                                                 {QStringLiteral("after"), shortId(record.after)}}));
    }
    return lines.join(QLatin1Char('\n'));
}

/// One action as a card: an icon for how it ended, its name, the result on the right, and when,
/// where and what it kept on the line below.
class ActionCardDelegate final : public RowDelegateBase {
public:
    using RowDelegateBase::RowDelegateBase;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        const int gap = Theme::instance().size(QStringLiteral("rowGap"), 2);
        return {option.rect.width(), QFontMetrics(titleFont()).height() + QFontMetrics(themeFont(QStringLiteral("sm"))).height()
                                         + 2 * themeSpace(QStringLiteral("sm")) + gap};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRect card = paintRowBackground(*painter, option, RowSurface::Card, QStringLiteral("color.bg.panel"));

        const bool succeeded = index.data(kSucceededRole).toBool();
        const QString tone = succeeded ? QStringLiteral("color.text.muted") : QStringLiteral("color.state.conflict");
        const int pad = themeSpace(QStringLiteral("sm"));
        const int icon = Theme::instance().size(QStringLiteral("icon.md"), 16);
        const QRect inner = card.adjusted(pad, pad, -pad, -pad);
        painter->drawPixmap(QRect(inner.left(), inner.top() + (inner.height() - icon) / 2, icon, icon),
                            themeIconPixmap(succeeded ? QStringLiteral("check") : QStringLiteral("warning"), icon, tone));

        const QFont title = titleFont();
        const QFont small = themeFont(QStringLiteral("sm"));
        const int titleHeight = QFontMetrics(title).height();
        const QString result = index.data(kResultRole).toString();
        const int resultWidth = fittingWidth(small, result);
        const QRect text = inner.adjusted(icon + pad, 0, 0, 0);

        painter->setFont(small);
        painter->setPen(themeColor(tone));
        painter->drawText(QRect(text.right() - resultWidth, text.top(), resultWidth, titleHeight),
                          Qt::AlignRight | Qt::AlignVCenter, result);

        const int titleWidth = text.width() - resultWidth - pad;
        painter->setFont(title);
        painter->setPen(themeColor(QStringLiteral("color.text.primary")));
        painter->drawText(QRect(text.left(), text.top(), titleWidth, titleHeight), Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(title).elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, titleWidth));

        painter->setFont(small);
        painter->setPen(themeColor(QStringLiteral("color.text.muted")));
        painter->drawText(QRect(text.left(), text.top() + titleHeight, text.width(), text.height() - titleHeight),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(small).elidedText(index.data(kSubtitleRole).toString(), Qt::ElideRight, text.width()));
        painter->restore();
    }

private:
    /// The bold name of the action.
    static QFont titleFont()
    {
        QFont font = themeFont(QStringLiteral("md"));
        font.setBold(true);
        return font;
    }
};

} // namespace

ActionLogView::ActionLogView(const core::RepositoryState &state, QWidget *parent)
    : QWidget(parent)
    , m_state(state)
    , m_pages(new QStackedWidget(this))
    , m_list(new QListWidget(this))
    , m_empty(new EmptyState(QStringLiteral("log"), core::L(QStringLiteral("actionLog.emptyTitle")),
                             core::L(QStringLiteral("actionLog.emptyBody")), this))
{
    m_list->setItemDelegate(new ActionCardDelegate(m_list));
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setMouseTracking(true);
    m_list->setAttribute(Qt::WA_Hover);
    m_list->viewport()->setAutoFillBackground(false);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setUniformItemSizes(true);
    m_list->setAccessibleName(core::L(QStringLiteral("actionLog.listName")));

    m_pages->addWidget(m_empty);
    m_pages->addWidget(m_list);

    auto *intro = new QLabel(core::L(QStringLiteral("actionLog.intro")), this);
    intro->setWordWrap(true);
    intro->setFont(themeFont(QStringLiteral("sm")));
    QPalette muted = intro->palette();
    muted.setColor(QPalette::WindowText, themeColor(QStringLiteral("color.text.muted")));
    intro->setPalette(muted);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addWidget(intro);
    layout->addWidget(m_pages, 1);

    connect(&m_state, &core::RepositoryState::statusChanged, this, [this] {
        if (isVisible())
            reload();
    });
}

void ActionLogView::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    reload();
}

void ActionLogView::reload()
{
    const QList<core::ActionRecord> records = core::ActionLog::read(m_state.localFolder());
    m_list->clear();
    m_pages->setCurrentWidget(records.isEmpty() ? static_cast<QWidget *>(m_empty) : m_list);
    for (const core::ActionRecord &record : records) {
        QString result = core::L(QStringLiteral("actionLog.done"));
        if (!record.succeeded) {
            result = record.errorCode.isEmpty()
                ? core::L(QStringLiteral("actionLog.stopped"))
                : core::L(QStringLiteral("actionLog.failed"), {{QStringLiteral("code"), record.errorCode}});
        }
        auto *item = new QListWidgetItem(record.what, m_list);
        item->setData(kSubtitleRole, subtitleText(record));
        item->setData(kResultRole, result);
        item->setData(kSucceededRole, record.succeeded);
        item->setToolTip(detailText(record));
    }
}

} // namespace gitease::ui
