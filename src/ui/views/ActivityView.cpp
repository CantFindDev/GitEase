#include "ui/views/ActivityView.h"

#include "core/i18n/Localization.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/OperationFeedback.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/components/Labels.h"
#include "ui/components/Paint.h"
#include "ui/components/RowDelegateBase.h"
#include "ui/components/Skeleton.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/ActivityCharts.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QAbstractListModel>
#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QResizeEvent>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QVBoxLayout>

#include <algorithm>

namespace gitease::ui {

/// The snapshots the Activity section lists, newest first: a plain list over what was loaded, so
/// a project's whole history costs nothing to show.
class ActivitySnapshotModel final : public QAbstractListModel {
public:
    using QAbstractListModel::QAbstractListModel;

    /// Replaces what is listed.
    void setSnapshots(const QList<core::Snapshot> &snapshots)
    {
        beginResetModel();
        m_snapshots = snapshots;
        endResetModel();
    }
    /// The snapshot on `row`, or null.
    const core::Snapshot *snapshotAt(int row) const { return row >= 0 && row < m_snapshots.size() ? &m_snapshots.at(row) : nullptr; }

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_snapshots.size()); }
    QVariant data(const QModelIndex &index, int role) const override
    {
        const core::Snapshot *snapshot = snapshotAt(index.row());
        if (!snapshot || (role != Qt::DisplayRole && role != Qt::AccessibleTextRole && role != Qt::ToolTipRole))
            return {};
        if (role == Qt::ToolTipRole)
            return snapshot->subject;
        return core::L(QStringLiteral("activity.snapshotRow"),
                       {{QStringLiteral("title"), snapshot->subject}, {QStringLiteral("name"), snapshot->authorName}});
    }

private:
    QList<core::Snapshot> m_snapshots;
};

namespace {

/// Below this width the charts, and the two lists, go under each other.
constexpr int kSideBySideFrom = 760;
/// A person's row draws its small chart only when the row is at least this wide.
constexpr int kSparklineFrom = 520;
/// How wide a person's small chart and their steadiness meter are.
constexpr int kSparklineWidth = 120;
constexpr int kMeterWidth = 96;
/// The key the charts know everyone past the theme's colours by.
const QString kOthersKey = QStringLiteral("*");

/// The people list keeps each person's email here.
constexpr int kEmailRole = Qt::UserRole + 1;

/// The wording key for how steady somebody is.
QString steadinessKey(core::Steadiness kind)
{
    switch (kind) {
    case core::Steadiness::Steady:
        return QStringLiteral("steady");
    case core::Steadiness::Uneven:
        return QStringLiteral("uneven");
    case core::Steadiness::Bursts:
        return QStringLiteral("bursts");
    case core::Steadiness::Unknown:
        break;
    }
    return QStringLiteral("unknown");
}

/// "42 snapshots · on 12 days".
QString countLine(const core::PersonActivity &person)
{
    return core::L(QStringLiteral("activity.countLine"),
                   {{QStringLiteral("snapshots"), core::Ln(QStringLiteral("activity.snapshots"), person.count)},
                    {QStringLiteral("days"), core::Ln(QStringLiteral("activity.onDays"), person.activeDays)}});
}

/// A raised card with a title over whatever it holds, on the colour the charts are checked against.
class ChartCard final : public QWidget {
public:
    ChartCard(const QString &title, QWidget *parent)
        : QWidget(parent)
        , m_body(new QVBoxLayout)
    {
        auto *heading = new QLabel(title, this);
        QFont bold = themeFont(QStringLiteral("md"));
        bold.setBold(true);
        heading->setFont(bold);
        auto *layout = new QVBoxLayout(this);
        const int pad = themeSpace(QStringLiteral("md"));
        layout->setContentsMargins(pad, pad, pad, pad);
        layout->setSpacing(themeSpace(QStringLiteral("sm")));
        layout->addWidget(heading);
        layout->addLayout(m_body, 1);
    }
    /// Where the card's content goes.
    QVBoxLayout *body() const { return m_body; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        CardStyle style;
        style.fillToken = QStringLiteral("color.bg.card");
        style.outlined = true;
        paintCard(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), style);
    }

private:
    QVBoxLayout *m_body;
};

/// A person's row: their place, picture, name and snapshots, a small chart of when, and how steady.
class PersonDelegate final : public RowDelegateBase {
public:
    PersonDelegate(const core::ActivitySummary &summary, QObject *parent)
        : RowDelegateBase(parent)
        , m_summary(summary)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return {0, themeSize(QStringLiteral("avatar.lg"), 32) + 2 * themeSpace(QStringLiteral("sm")) + themeSize(QStringLiteral("rowGap"), 2)};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        if (index.row() >= m_summary.people.size())
            return;
        const core::PersonActivity &person = m_summary.people.at(index.row());
        const Theme &theme = Theme::instance();
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRect card = paintRowBackground(*painter, option, RowSurface::Card, QStringLiteral("color.bg.card"));
        const int pad = themeSpace(QStringLiteral("sm"));
        const QColor primary = theme.color(QStringLiteral("color.text.primary"));
        const QColor muted = theme.color(QStringLiteral("color.text.muted"));
        const QFont small = themeFont(QStringLiteral("sm"));
        QFont name = themeFont(QStringLiteral("md"));
        name.setBold(true);
        const QFontMetrics smallMetrics(small);
        const QFontMetrics nameMetrics(name);

        // Their place in the order asked for.
        int left = card.left() + pad;
        const int placeWidth = fittingWidth(small, QLocale().toString(int(m_summary.people.size())));
        painter->setFont(small);
        painter->setPen(muted);
        painter->drawText(QRect(left, card.top(), placeWidth, card.height()), Qt::AlignRight | Qt::AlignVCenter,
                          QLocale().toString(index.row() + 1));
        left += placeWidth + pad;

        const int avatar = themeSize(QStringLiteral("avatar.lg"), 32);
        paintAvatar(*painter, QRectF(left, card.center().y() - avatar / 2.0 + 0.5, avatar, avatar), person.name, person.email);
        left += avatar + pad;

        // How steady, at the right: the word, and a meter under it when there is enough to tell.
        const core::Steadiness kind = person.kind();
        const QString word = core::L(QStringLiteral("activity.steadiness.") + steadinessKey(kind));
        const int steadyWidth = std::max(kMeterWidth, fittingWidth(small, word));
        const int steadyLeft = card.right() - pad - steadyWidth;
        const int meterHeight = themeSpace(QStringLiteral("xs"));
        const int steadyBlock = smallMetrics.height() + themeSpace(QStringLiteral("xs")) + meterHeight;
        const int steadyTop = card.center().y() - steadyBlock / 2;
        painter->setPen(kind == core::Steadiness::Unknown ? muted : primary);
        painter->drawText(QRect(steadyLeft, steadyTop, steadyWidth, smallMetrics.height()), Qt::AlignRight | Qt::AlignVCenter, word);
        const QRectF track(card.right() - pad - kMeterWidth, steadyTop + smallMetrics.height() + themeSpace(QStringLiteral("xs")),
                           kMeterWidth, meterHeight);
        painter->setPen(Qt::NoPen);
        painter->setBrush(theme.color(QStringLiteral("color.line.subtle")));
        painter->drawRoundedRect(track, meterHeight / 2.0, meterHeight / 2.0);
        if (kind != core::Steadiness::Unknown) {
            painter->setBrush(theme.color(QStringLiteral("color.accent.text")));
            painter->drawRoundedRect(QRectF(track.left(), track.top(), std::max<qreal>(meterHeight, track.width() * person.steadiness),
                                            track.height()),
                                     meterHeight / 2.0, meterHeight / 2.0);
        }
        int right = steadyLeft - 2 * pad;

        // When they saved, as small bars in their chart colour.
        if (card.width() >= kSparklineFrom && !person.perBar.isEmpty()) {
            const QRectF spark(right - kSparklineWidth, card.top() + pad, kSparklineWidth, card.height() - 2 * pad);
            const int fullest = std::max(1, *std::max_element(person.perBar.cbegin(), person.perBar.cend()));
            const qreal slot = spark.width() / person.perBar.size();
            const qreal barWidth = std::max(1.0, slot - 1);
            painter->setBrush(seriesColorOf(person));
            for (int bar = 0; bar < person.perBar.size(); ++bar) {
                if (person.perBar.at(bar) == 0)
                    continue;
                const qreal height = std::max(1.5, spark.height() * person.perBar.at(bar) / fullest);
                painter->drawRect(QRectF(spark.left() + bar * slot, spark.bottom() - height, barWidth, height));
            }
            painter->setPen(QPen(theme.color(QStringLiteral("color.line.subtle")), 1.0));
            painter->drawLine(QPointF(spark.left(), spark.bottom() + 0.5), QPointF(spark.right(), spark.bottom() + 0.5));
            right = int(spark.left()) - 2 * pad;
        }

        // The name with their chart colour beside it, and what they saved under it.
        const int block = nameMetrics.height() + smallMetrics.height();
        const int top = card.center().y() - block / 2;
        const qreal swatch = pad + 2;
        painter->setPen(Qt::NoPen);
        painter->setBrush(seriesColorOf(person));
        painter->drawRoundedRect(QRectF(left, top + (nameMetrics.height() - swatch) / 2.0, swatch, swatch), 2, 2);
        const int nameLeft = left + int(swatch) + pad;
        painter->setFont(name);
        painter->setPen(primary);
        painter->drawText(QRect(nameLeft, top, right - nameLeft, nameMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
                          nameMetrics.elidedText(person.name, Qt::ElideRight, right - nameLeft));
        painter->setFont(small);
        painter->setPen(muted);
        painter->drawText(QRect(left, top + nameMetrics.height(), right - left, smallMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
                          smallMetrics.elidedText(countLine(person), Qt::ElideRight, right - left));
        painter->restore();
    }

private:
    /// The colour the charts draw `person` in.
    static QColor seriesColorOf(const core::PersonActivity &person)
    {
        const Theme &theme = Theme::instance();
        return person.series < theme.seriesColorCount() ? theme.seriesColor(person.series)
                                                         : theme.color(QStringLiteral("color.seriesOther"));
    }

    const core::ActivitySummary &m_summary;
};

/// A snapshot's row: its title, then who saved it and when.
class SnapshotDelegate final : public RowDelegateBase {
public:
    using RowDelegateBase::RowDelegateBase;

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return {0, QFontMetrics(themeFont(QStringLiteral("md"))).height() + QFontMetrics(themeFont(QStringLiteral("sm"))).height()
                       + 2 * themeSpace(QStringLiteral("sm")) + themeSize(QStringLiteral("rowGap"), 2)};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto *model = static_cast<const ActivitySnapshotModel *>(index.model());
        const core::Snapshot *snapshot = model->snapshotAt(index.row());
        if (!snapshot)
            return;
        const Theme &theme = Theme::instance();
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRect card = paintRowBackground(*painter, option, RowSurface::Card, QStringLiteral("color.bg.card"));
        const int pad = themeSpace(QStringLiteral("sm"));
        const QFont title = themeFont(QStringLiteral("md"));
        const QFont small = themeFont(QStringLiteral("sm"));
        const QFontMetrics titleMetrics(title);
        const QFontMetrics smallMetrics(small);
        const int avatar = themeSize(QStringLiteral("avatar.md"), 24);
        paintAvatar(*painter, QRectF(card.left() + pad, card.center().y() - avatar / 2.0 + 0.5, avatar, avatar), snapshot->authorName,
                    snapshot->authorEmail);
        const int left = card.left() + 2 * pad + avatar;
        const int width = card.right() - pad - left;
        const int top = card.center().y() - (titleMetrics.height() + smallMetrics.height()) / 2;
        painter->setFont(title);
        painter->setPen(theme.color(QStringLiteral("color.text.primary")));
        painter->drawText(QRect(left, top, width, titleMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
                          titleMetrics.elidedText(snapshot->subject, Qt::ElideRight, width));
        const QString who = core::L(QStringLiteral("activity.whoWhen"),
                                    {{QStringLiteral("name"), snapshot->authorName},
                                     {QStringLiteral("when"), TimelineDelegate::friendlyTime(snapshot->when, QDateTime::currentDateTime())}});
        painter->setFont(small);
        painter->setPen(theme.color(QStringLiteral("color.text.muted")));
        painter->drawText(QRect(left, top + titleMetrics.height(), width, smallMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
                          smallMetrics.elidedText(who, Qt::ElideRight, width));
        painter->restore();
    }
};

/// A list the way every section's lists are set up: no frame, smooth scrolling, hover, its own background.
void styleList(QListView *list)
{
    list->setFrameShape(QFrame::NoFrame);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setResizeMode(QListView::Adjust);
    list->setUniformItemSizes(true);
    list->setMouseTracking(true);
    list->setAttribute(Qt::WA_Hover);
    list->viewport()->setAutoFillBackground(false);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
}

} // namespace

ActivityView::ActivityView(core::IGitBackend &backend, QWidget *parent)
    : QWidget(parent)
    , m_backend(backend)
    , m_state(*backend.state())
    , m_header(new PaneHeader(QStringLiteral("activity"), core::L(QStringLiteral("activity.title")), this))
    , m_range(new SegmentedToggle(this))
    , m_order(new SegmentedToggle(this))
    , m_stack(new QStackedWidget(this))
    , m_content(new QWidget(this))
    , m_empty(new EmptyState(MascotFace::Calm, QString(), QString(), this))
    , m_chartsRow(new QBoxLayout(QBoxLayout::LeftToRight))
    , m_listsRow(new QBoxLayout(QBoxLayout::LeftToRight))
    , m_bars(new ActivityBars(this))
    , m_donut(new ActivityDonut(this))
    , m_legend(new ActivityLegend(this))
    , m_people(new QListView(this))
    , m_peopleModel(new QStandardItemModel(this))
    , m_snapshotList(new QListView(this))
    , m_snapshotModel(new ActivitySnapshotModel(this))
    , m_snapshotsHeading(new QLabel(this))
    , m_everyone(new PillButton(core::L(QStringLiteral("activity.showEveryone")), PillButton::Variant::Ghost, this))
{
    for (const QString &range : {QStringLiteral("month"), QStringLiteral("quarter"), QStringLiteral("year"), QStringLiteral("everything")})
        m_range->addOption(QString(), core::L(QStringLiteral("activity.range.") + range));
    m_range->setCurrentIndex(0);
    m_range->setAccessibleName(core::L(QStringLiteral("activity.range.name")));
    m_range->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_header->addAction(m_range);
    connect(m_range, &SegmentedToggle::currentIndexChanged, this, [this] { rebuild(); });

    for (const QString &order : {QStringLiteral("overall"), QStringLiteral("count"), QStringLiteral("steadiest")})
        m_order->addOption(QString(), core::L(QStringLiteral("activity.order.") + order));
    m_order->setCurrentIndex(0);
    m_order->setAccessibleName(core::L(QStringLiteral("activity.order.name")));
    m_order->setToolTip(core::L(QStringLiteral("activity.order.hint")));
    m_order->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(m_order, &SegmentedToggle::currentIndexChanged, this, [this] { rebuild(); });

    // ---- The charts ----
    auto *barsCard = new ChartCard(core::L(QStringLiteral("activity.overTime")), m_content);
    barsCard->body()->addWidget(m_bars, 1);
    auto *shareCard = new ChartCard(core::L(QStringLiteral("activity.whoSaved")), m_content);
    auto *shareRow = new QHBoxLayout;
    shareRow->setSpacing(themeSpace(QStringLiteral("lg")));
    shareRow->addWidget(m_donut, 1);
    shareRow->addWidget(m_legend, 1);
    shareCard->body()->addLayout(shareRow, 1);
    m_chartsRow->setSpacing(themeSpace(QStringLiteral("md")));
    m_chartsRow->addWidget(barsCard, 3);
    m_chartsRow->addWidget(shareCard, 2);

    // ---- The people, in order ----
    m_people->setModel(m_peopleModel);
    m_people->setItemDelegate(new PersonDelegate(m_summary, m_people));
    styleList(m_people);
    m_people->setAccessibleName(core::L(QStringLiteral("activity.people")));
    connect(m_people, &QListView::clicked, this, [this](const QModelIndex &index) {
        // A second click on the chosen person goes back to everyone.
        const QString email = index.data(kEmailRole).toString();
        choosePerson(email == m_chosen ? QString() : email);
    });
    connect(m_people, &QListView::activated, this, [this](const QModelIndex &index) { choosePerson(index.data(kEmailRole).toString()); });
    connect(m_people, &QWidget::customContextMenuRequested, this, &ActivityView::showPersonMenu);
    auto *peopleHeading = new QHBoxLayout;
    peopleHeading->setSpacing(themeSpace(QStringLiteral("sm")));
    peopleHeading->addWidget(new SectionLabel(core::L(QStringLiteral("activity.peopleHeading")), m_content));
    peopleHeading->addStretch(1);
    peopleHeading->addWidget(m_order);
    auto *peopleColumn = new QVBoxLayout;
    peopleColumn->setSpacing(themeSpace(QStringLiteral("sm")));
    peopleColumn->addLayout(peopleHeading);
    peopleColumn->addWidget(m_people, 1);

    // ---- Their snapshots ----
    m_snapshotList->setModel(m_snapshotModel);
    m_snapshotList->setItemDelegate(new SnapshotDelegate(m_snapshotList));
    styleList(m_snapshotList);
    m_snapshotList->setMinimumHeight(240);
    const auto open = [this](const QModelIndex &index) {
        if (const core::Snapshot *snapshot = m_snapshotModel->snapshotAt(index.row()))
            emit snapshotRequested(*snapshot);
    };
    connect(m_snapshotList, &QListView::clicked, this, open);
    connect(m_snapshotList, &QListView::activated, this, open);
    connect(m_snapshotList, &QWidget::customContextMenuRequested, this, &ActivityView::showSnapshotMenu);
    QFont headingFont = themeFont(QStringLiteral("sm"));
    headingFont.setBold(true);
    m_snapshotsHeading->setFont(headingFont);
    m_snapshotsHeading->setForegroundRole(QPalette::PlaceholderText);
    m_everyone->hide();
    connect(m_everyone, &QPushButton::clicked, this, [this] { choosePerson({}); });
    auto *snapshotsHeading = new QHBoxLayout;
    snapshotsHeading->setSpacing(themeSpace(QStringLiteral("sm")));
    snapshotsHeading->addWidget(m_snapshotsHeading, 1);
    snapshotsHeading->addWidget(m_everyone);
    // The heading keeps its height whether or not the button shows, so the two lists start level.
    auto *headingBox = new QWidget(m_content);
    headingBox->setLayout(snapshotsHeading);
    snapshotsHeading->setContentsMargins(0, 0, 0, 0);
    headingBox->setFixedHeight(themeSize(QStringLiteral("controlSmall"), 24));
    auto *snapshotsColumn = new QVBoxLayout;
    snapshotsColumn->setSpacing(themeSpace(QStringLiteral("sm")));
    snapshotsColumn->addWidget(headingBox);
    snapshotsColumn->addWidget(m_snapshotList, 1);
    m_listsRow->setSpacing(themeSpace(QStringLiteral("md")));
    m_listsRow->addLayout(peopleColumn, 3);
    m_listsRow->addLayout(snapshotsColumn, 2);

    auto *contentLayout = new QVBoxLayout(m_content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(themeSpace(QStringLiteral("lg")));
    contentLayout->addLayout(m_chartsRow);
    contentLayout->addLayout(m_listsRow, 1);

    // Narrow, everything goes under each other and the section scrolls as one page.
    auto *scroll = new QScrollArea(this);
    scroll->setWidget(m_content);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->viewport()->setAutoFillBackground(false);
    m_content->setAutoFillBackground(false);
    m_skeleton = Skeleton::covering(Skeleton::Shape::Activity, scroll);

    m_stack->addWidget(scroll);
    m_stack->addWidget(m_empty);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
    layout->addWidget(m_header);
    layout->addWidget(m_stack, 1);

    connect(&m_state, &core::RepositoryState::statusChanged, this, [this] {
        if (m_active && stateKey() != m_loadedFor)
            reload();
    });
}

void ActivityView::setActive(bool active)
{
    m_active = active;
    if (active && stateKey() != m_loadedFor)
        reload();
}

QString ActivityView::stateKey() const
{
    const core::RepoStatus &status = m_state.status();
    return QStringList{m_state.root(), status.versionName, status.headCommit, status.upstream, QString::number(status.behindCount)}
        .join(QLatin1Char('|'));
}

void ActivityView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const QBoxLayout::Direction direction = width() >= kSideBySideFrom ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom;
    if (m_chartsRow->direction() != direction) {
        m_chartsRow->setDirection(direction);
        m_listsRow->setDirection(direction);
    }
}

void ActivityView::reload()
{
    if (!m_state.isOpen() || !m_state.hasStatus())
        return;
    if (m_loading) {
        m_reloadAgain = true;
        return;
    }
    m_loading = true;
    m_loadedFor = stateKey();
    if (!m_loaded) {
        m_stack->setCurrentIndex(0);
        m_skeleton->start(core::L(QStringLiteral("operation.loadingActivity")));
    }
    auto loaded = std::make_shared<QList<core::Snapshot>>();
    QPointer<ActivityView> self(this);
    onFinished(this, m_backend.loadActivity([loaded](const QList<core::Snapshot> &snapshots) { *loaded = snapshots; }),
               [this, self, loaded] {
                   if (!self)
                       return;
                   m_loading = false;
                   m_loaded = true;
                   m_skeleton->stop();
                   m_snapshots = std::move(*loaded);
                   rebuild();
                   if (m_reloadAgain) {
                       m_reloadAgain = false;
                       reload();
                   }
               },
               [this, self](const core::UserFacingError &error) {
                   if (!self)
                       return;
                   m_loading = false;
                   m_skeleton->stop();
                   m_header->setSubtitle({});
                   m_empty->setFace(MascotFace::Sad);
                   m_empty->setText(error.title(), error.message());
                   m_stack->setCurrentWidget(m_empty);
               });
}

QString ActivityView::seriesKey(const core::PersonActivity &person) const
{
    return person.series < Theme::instance().seriesColorCount() ? person.email : kOthersKey;
}

QList<ActivitySeries> ActivityView::buildSeries() const
{
    const Theme &theme = Theme::instance();
    QList<const core::PersonActivity *> people;
    for (const core::PersonActivity &person : m_summary.people)
        people.append(&person);
    // In the order of their colours, which never changes, rather than of the list.
    std::sort(people.begin(), people.end(), [](const core::PersonActivity *a, const core::PersonActivity *b) { return a->series < b->series; });
    QList<ActivitySeries> all;
    ActivitySeries others;
    others.key = kOthersKey;
    others.name = core::L(QStringLiteral("activity.everyoneElse"));
    others.color = theme.color(QStringLiteral("color.seriesOther"));
    others.perBar = QList<int>(m_summary.barStarts.size(), 0);
    for (const core::PersonActivity *person : std::as_const(people)) {
        if (person->series < theme.seriesColorCount()) {
            all.append({person->email, person->name, theme.seriesColor(person->series), person->count, person->perBar});
            continue;
        }
        others.count += person->count;
        for (qsizetype bar = 0; bar < others.perBar.size(); ++bar)
            others.perBar[bar] += person->perBar.value(bar);
    }
    if (others.count > 0)
        all.append(others);
    return all;
}

void ActivityView::rebuild()
{
    if (!m_loaded)
        return;
    const auto range = static_cast<core::ActivityRange>(std::clamp(m_range->currentIndex(), 0, 3));
    const auto order = static_cast<core::ActivityOrder>(std::clamp(m_order->currentIndex(), 0, 2));
    m_summary = core::summariseActivity(m_snapshots, range, order, QDate::currentDate());

    if (m_summary.isEmpty()) {
        m_header->setSubtitle({});
        m_empty->setFace(MascotFace::Calm);
        if (m_snapshots.isEmpty())
            m_empty->setText(core::L(QStringLiteral("activity.emptyTitle")), core::L(QStringLiteral("activity.emptyBody")));
        else
            m_empty->setText(core::L(QStringLiteral("activity.quietTitle")), core::L(QStringLiteral("activity.quietBody")));
        m_stack->setCurrentWidget(m_empty);
        return;
    }
    m_stack->setCurrentIndex(0);
    m_header->setSubtitle(core::L(QStringLiteral("activity.summary"),
                                  {{QStringLiteral("snapshots"), core::Ln(QStringLiteral("activity.snapshots"), m_summary.total)},
                                   {QStringLiteral("people"), core::Ln(QStringLiteral("activity.peopleCount"), int(m_summary.people.size()))}}));

    const QList<ActivitySeries> series = buildSeries();
    m_bars->setData(series, m_summary.barStarts, m_summary.barDays);
    m_donut->setData(series);
    m_legend->setData(series);

    // Whoever was picked out stays picked out, if they saved anything in this time.
    const QString chosen = m_chosen;
    m_peopleModel->clear();
    int chosenRow = -1;
    for (const core::PersonActivity &person : std::as_const(m_summary.people)) {
        const QString hint = core::L(QStringLiteral("activity.steadiness.") + steadinessKey(person.kind()) + QStringLiteral("Hint"));
        const QString said = core::L(QStringLiteral("activity.personRow"),
                                     {{QStringLiteral("name"), person.name}, {QStringLiteral("what"), countLine(person)},
                                      {QStringLiteral("steady"), hint}});
        auto *item = new QStandardItem(said);
        item->setData(person.email, kEmailRole);
        item->setToolTip(hint);
        item->setEditable(false);
        if (person.email == chosen)
            chosenRow = m_peopleModel->rowCount();
        m_peopleModel->appendRow(item);
    }
    // Under each other the list is as tall as its people; side by side it shares the room there is.
    const int rowHeight = m_people->sizeHintForRow(0);
    m_people->setMinimumHeight(rowHeight * int(std::min<qsizetype>(m_summary.people.size(), 5)));
    m_chosen = chosenRow >= 0 ? chosen : QString();
    if (chosenRow >= 0)
        m_people->setCurrentIndex(m_peopleModel->index(chosenRow, 0));
    choosePerson(m_chosen);
}

void ActivityView::choosePerson(const QString &email)
{
    m_chosen = email;
    const core::PersonActivity *person = nullptr;
    for (int row = 0; row < m_summary.people.size(); ++row) {
        if (!email.isEmpty() && m_summary.people.at(row).email == email) {
            person = &m_summary.people.at(row);
            m_people->setCurrentIndex(m_peopleModel->index(row, 0));
        }
    }
    if (!person) {
        m_chosen.clear();
        m_people->clearSelection();
        m_people->setCurrentIndex({});
    }
    const QString key = person ? seriesKey(*person) : QString();
    m_bars->setHighlighted(key);
    m_donut->setHighlighted(key);
    m_everyone->setVisible(person != nullptr);
    m_snapshotsHeading->setText(person ? core::L(QStringLiteral("activity.snapshotsBy"), {{QStringLiteral("name"), person->name}})
                                       : core::L(QStringLiteral("activity.latestSnapshots")));
    m_snapshotList->setAccessibleName(m_snapshotsHeading->text());
    showSnapshots();
}

void ActivityView::showSnapshots()
{
    QList<core::Snapshot> shown;
    for (const core::PersonActivity &person : std::as_const(m_summary.people)) {
        if (m_chosen.isEmpty() || person.email == m_chosen)
            shown += person.snapshots;
    }
    if (m_chosen.isEmpty())
        std::sort(shown.begin(), shown.end(), [](const core::Snapshot &a, const core::Snapshot &b) { return a.when > b.when; });
    m_snapshotModel->setSnapshots(shown);
    m_snapshotList->scrollToTop();
}

void ActivityView::showPersonMenu(const QPoint &position)
{
    const QModelIndex index = m_people->indexAt(position);
    if (!index.isValid() || index.row() >= m_summary.people.size())
        return;
    const core::PersonActivity &person = m_summary.people.at(index.row());
    const QString email = person.email;
    QMenu menu(this);
    if (email == m_chosen) {
        connect(menu.addAction(m_everyone->text()), &QAction::triggered, this, [this] { choosePerson({}); });
    } else {
        connect(menu.addAction(themeIcon(QStringLiteral("snapshot")),
                               core::L(QStringLiteral("activity.showOnly"), {{QStringLiteral("name"), person.name}})),
                &QAction::triggered, this, [this, email] { choosePerson(email); });
    }
    menu.exec(m_people->viewport()->mapToGlobal(position));
}

void ActivityView::showSnapshotMenu(const QPoint &position)
{
    const core::Snapshot *at = m_snapshotModel->snapshotAt(m_snapshotList->indexAt(position).row());
    if (!at)
        return;
    const core::Snapshot snapshot = *at;
    QMenu menu(this);
    connect(menu.addAction(themeIcon(QStringLiteral("versions")), core::L(QStringLiteral("activity.showSnapshot"))), &QAction::triggered,
            this, [this, snapshot] { emit snapshotRequested(snapshot); });
    menu.exec(m_snapshotList->viewport()->mapToGlobal(position));
}

} // namespace gitease::ui
