#include "ui/views/ReservedFilesView.h"

#include "platform/IPlatform.h"
#include "core/fs/PathUtils.h"
#include "core/i18n/Localization.h"
#include "core/model/FileLock.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/OperationFeedback.h"
#include "ui/components/Buttons.h"
#include "ui/components/FileMenu.h"
#include "ui/components/Labels.h"
#include "ui/components/Paint.h"
#include "ui/preview/ThumbnailService.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QContextMenuEvent>
#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>

namespace gitease::ui {
namespace {

/// The picture on a row, in logical pixels.
constexpr int kPictureSide = 32;

/// One reservation as a file-row card.
class ReservedRow final : public QWidget {
public:
    ReservedRow(const core::FileLock &lock, const QString &root, core::IGitBackend &backend, const platform::IPlatform &platform,
                QWidget *parent)
        : QWidget(parent)
        , m_lock(lock)
        , m_backend(backend)
        , m_platform(platform)
    {
        const QString name = lock.path.section(QLatin1Char('/'), -1);
        const QString folder = lock.path.contains(QLatin1Char('/')) ? lock.path.section(QLatin1Char('/'), 0, -2)
                                                                    : core::L(QStringLiteral("inspector.projectFolder"));
        const QString when = TimelineDelegate::friendlyTime(lock.lockedAt, QDateTime::currentDateTime());

        auto *picture = new QLabel(this);
        picture->setFixedSize(kPictureSide, kPictureSide);
        picture->setAlignment(Qt::AlignCenter);
        const qreal ratio = devicePixelRatioF();
        QPixmap thumbnail = root.isEmpty() ? QPixmap()
                                           : ThumbnailService::instance().thumbnail(core::PathUtils::absolutePath(root, lock.path),
                                                                                     int(kPictureSide * ratio));
        if (!thumbnail.isNull()) {
            thumbnail.setDevicePixelRatio(ratio);
            picture->setPixmap(thumbnail);
        } else {
            picture->setPixmap(themeIconPixmap(fileKindIcon(lock.path), kPictureSide - 8, kindColorToken(fileKindIcon(lock.path))));
        }

        auto *title = new QLabel(name, this);
        QFont bold = title->font();
        bold.setBold(true);
        title->setFont(bold);
        auto *where = new QLabel(core::PathUtils::shortPath(folder), this);
        where->setFont(themeFont(QStringLiteral("sm")));
        where->setForegroundRole(QPalette::PlaceholderText);
        auto *names = new QVBoxLayout;
        names->setSpacing(0);
        names->addWidget(title);
        names->addWidget(where);

        auto *since = new QLabel(lock.mine ? core::L(QStringLiteral("reserved.when"), {{QStringLiteral("when"), when}})
                                           : core::L(QStringLiteral("reserved.whoWhen"), {{QStringLiteral("person"), lock.owner}, {QStringLiteral("when"), when}}),
                                 this);
        since->setForegroundRole(QPalette::PlaceholderText);

        auto *row = new QHBoxLayout(this);
        const int pad = themeSpace(QStringLiteral("sm"));
        row->setContentsMargins(pad, pad, pad, pad);
        row->setSpacing(themeSpace(QStringLiteral("md")));
        row->addWidget(picture);
        row->addLayout(names, 1);
        row->addWidget(since);
        if (lock.mine) {
            auto *giveBack = new PillButton(core::L(QStringLiteral("reserved.giveBack")), PillButton::Variant::Secondary, this);
            giveBack->setIconName(QStringLiteral("unlock"));
            giveBack->setToolTip(core::L(QStringLiteral("reserved.giveBackHint")));
            const QString path = lock.path;
            core::IGitBackend *api = &backend;
            QObject::connect(giveBack, &QPushButton::clicked, this, [this, api, path] {
                whenSucceeded(this, api->unlockFile(path), [] {});
            });
            row->addWidget(giveBack);
        } else {
            auto *only = new QLabel(core::L(QStringLiteral("reserved.onlyThey"), {{QStringLiteral("person"), lock.owner}}), this);
            only->setFont(themeFont(QStringLiteral("sm")));
            only->setForegroundRole(QPalette::PlaceholderText);
            row->addWidget(only);
        }
        setAccessibleName(name);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        CardStyle style;
        style.outlined = true;
        paintCard(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), style);
    }

    /// The row's Give it back, then what the viewer offers for the file.
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        QMenu menu(this);
        menu.setToolTipsVisible(true);
        if (m_lock.mine) {
            QAction *giveBack = menu.addAction(themeIcon(QStringLiteral("unlock")), core::L(QStringLiteral("reserved.giveBack")));
            giveBack->setToolTip(core::L(QStringLiteral("reserved.giveBackHint")));
            const QString path = m_lock.path;
            core::IGitBackend *api = &m_backend;
            connect(giveBack, &QAction::triggered, this, [this, api, path] { whenSucceeded(this, api->unlockFile(path), [] {}); });
            menu.addSeparator();
        }
        addFileOpenActions(menu, this, m_backend, m_platform, m_lock.path);
        menu.exec(event->globalPos());
    }

private:
    core::FileLock m_lock;
    core::IGitBackend &m_backend;
    const platform::IPlatform &m_platform;
};

} // namespace

ReservedFilesView::ReservedFilesView(core::IGitBackend &backend, const platform::IPlatform &platform, QWidget *parent)
    : QWidget(parent)
    , m_backend(backend)
    , m_platform(platform)
    , m_scroll(new QScrollArea(this))
    , m_list(new QWidget(this))
    , m_rows(new QVBoxLayout(m_list))
    , m_empty(new EmptyState(QStringLiteral("lock"), core::L(QStringLiteral("reserved.emptyTitle")),
                             core::L(QStringLiteral("reserved.emptyBody")), this))
{
    auto *header = new PaneHeader(QStringLiteral("lock"), core::L(QStringLiteral("reserved.title")), this);
    header->setSubtitle(core::L(QStringLiteral("reserved.intro")));
    auto *checkNow = new PillButton(core::L(QStringLiteral("reserved.checkNow")), PillButton::Variant::Ghost, header);
    checkNow->setIconName(QStringLiteral("refresh"));
    checkNow->setToolTip(core::L(QStringLiteral("reserved.checkNowHint")));
    connect(checkNow, &QPushButton::clicked, this, [this] { whenSucceeded(this, m_backend.refreshLocks(), [] {}); });
    header->addAction(checkNow);

    m_rows->setContentsMargins(0, 0, 0, 0);
    m_rows->setSpacing(themeSpace(QStringLiteral("xs")));
    auto *scroll = static_cast<QScrollArea *>(m_scroll);
    scroll->setWidget(m_list);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->viewport()->setAutoFillBackground(false);
    m_list->setAutoFillBackground(false);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
    layout->addWidget(header);
    layout->addWidget(scroll, 1);
    layout->addWidget(m_empty, 1);

    if (core::RepositoryState *state = m_backend.state())
        connect(state, &core::RepositoryState::locksChanged, this, &ReservedFilesView::rebuild);
    connect(&ThumbnailService::instance(), &ThumbnailService::ready, this, [this](const QString &path) {
        const core::RepositoryState *state = m_backend.state();
        if (!state || !isVisible())
            return;
        for (const core::FileLock &lock : state->locks()) {
            if (core::PathUtils::absolutePath(state->root(), lock.path) == path) {
                rebuild();
                return;
            }
        }
    });
    rebuild();
}

void ReservedFilesView::rebuild()
{
    while (QLayoutItem *item = m_rows->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const core::RepositoryState *state = m_backend.state();
    QList<core::FileLock> mine;
    QList<core::FileLock> others;
    if (state) {
        for (const core::FileLock &lock : state->locks())
            (lock.mine ? mine : others).append(lock);
    }
    const auto byPath = [](const core::FileLock &a, const core::FileLock &b) { return a.path.localeAwareCompare(b.path) < 0; };
    std::sort(mine.begin(), mine.end(), byPath);
    std::sort(others.begin(), others.end(), byPath);
    const QString root = state ? state->root() : QString();
    const auto addGroup = [this, &root](const QString &label, const QList<core::FileLock> &locks) {
        if (locks.isEmpty())
            return;
        m_rows->addWidget(new SectionLabel(label, m_list));
        for (const core::FileLock &lock : locks)
            m_rows->addWidget(new ReservedRow(lock, root, m_backend, m_platform, m_list));
        m_rows->addSpacing(themeSpace(QStringLiteral("sm")));
    };
    addGroup(core::L(QStringLiteral("reserved.byYou"), {{QStringLiteral("count"), mine.size()}}), mine);
    addGroup(core::L(QStringLiteral("reserved.byOthers"), {{QStringLiteral("count"), others.size()}}), others);
    m_rows->addStretch();
    const bool none = mine.isEmpty() && others.isEmpty();
    m_scroll->setVisible(!none);
    m_empty->setVisible(none);
}

} // namespace gitease::ui
