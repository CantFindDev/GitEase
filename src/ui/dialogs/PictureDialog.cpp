#include "ui/dialogs/PictureDialog.h"

#include "core/i18n/Localization.h"
#include "core/model/Presence.h"
#include "ui/components/AvatarPictures.h"
#include "ui/components/Buttons.h"
#include "ui/components/PictureEditor.h"
#include "ui/dialogs/CapybaraDialog.h"
#include "ui/dialogs/PictureCropDialog.h"
#include "ui/media/GifEncoder.h"
#include "ui/shell/Profile.h"
#include "ui/theme/Theme.h"

#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// The most frames a moving picture keeps; longer GIFs are cut short.
constexpr int kMaxFrames = 200;

} // namespace

PictureDialog::PictureDialog(const QPixmap &picture, const QImage &original, const QByteArray &gif, const QString &name, const QString &email,
                             QWidget *parent)
    : QDialog(parent)
    , m_picture(picture)
    , m_original(original)
    , m_gif(gif)
    , m_gifSource(gif)
    , m_name(name)
    , m_email(email)
    , m_preview(new PictureEditor(this))
    , m_problem(new QLabel(this))
{
    setWindowTitle(core::L(QStringLiteral("profile.pictureTitle")));
    auto *upload = new PillButton(core::L(QStringLiteral("profile.uploadPicture")), PillButton::Variant::Secondary, this);
    upload->setIconName(QStringLiteral("file-image"));
    upload->setToolTip(core::L(QStringLiteral("profile.uploadPictureHint")));
    connect(upload, &QPushButton::clicked, this, &PictureDialog::upload);
    auto *capybara = new PillButton(core::L(QStringLiteral("profile.makeCapybara")), PillButton::Variant::Secondary, this);
    capybara->setIconName(QStringLiteral("edit-file"));
    capybara->setToolTip(core::L(QStringLiteral("profile.makeCapybaraHint")));
    connect(capybara, &QPushButton::clicked, this, &PictureDialog::makeCapybara);
    auto *adjust = new PillButton(core::L(QStringLiteral("profile.adjustPicture")), PillButton::Variant::Secondary, this);
    adjust->setIconName(QStringLiteral("rename"));
    adjust->setToolTip(core::L(QStringLiteral("profile.adjustPictureHint")));
    connect(adjust, &QPushButton::clicked, this, &PictureDialog::adjust);
    m_adjust = adjust;
    auto *remove = new PillButton(core::L(QStringLiteral("profile.removePictureShort")), PillButton::Variant::Ghost, this);
    remove->setIconName(QStringLiteral("close"));
    remove->setToolTip(core::L(QStringLiteral("profile.removePictureHint")));
    connect(remove, &QPushButton::clicked, this, [this] {
        m_picture = {};
        m_original = {};
        m_gif.clear();
        m_gifSource.clear();
        refresh();
    });
    m_remove = remove;

    m_problem->setWordWrap(true);
    m_problem->setForegroundRole(QPalette::PlaceholderText);
    m_problem->hide();

    auto *actions = new QHBoxLayout;
    actions->setSpacing(themeSpace(QStringLiteral("sm")));
    actions->addStretch(1);
    actions->addWidget(upload);
    actions->addWidget(capybara);
    actions->addWidget(adjust);
    actions->addWidget(remove);
    actions->addStretch(1);

    auto *cancel = new PillButton(core::L(QStringLiteral("profiles.cancel")), PillButton::Variant::Secondary, this);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    auto *save = new PillButton(core::L(QStringLiteral("profile.save")), PillButton::Variant::Primary, this);
    connect(save, &QPushButton::clicked, this, &QDialog::accept);
    auto *footer = new QHBoxLayout;
    footer->setSpacing(themeSpace(QStringLiteral("sm")));
    footer->addStretch(1);
    footer->addWidget(cancel);
    footer->addWidget(save);

    auto *layout = new QVBoxLayout(this);
    const int gutter = themeSpace(QStringLiteral("lg"));
    layout->setContentsMargins(gutter, gutter, gutter, gutter);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
    layout->addWidget(m_preview, 0, Qt::AlignHCenter);
    layout->addLayout(actions);
    layout->addWidget(m_problem);
    layout->addSpacing(themeSpace(QStringLiteral("sm")));
    layout->addLayout(footer);
    setMinimumWidth(560);
    refresh();
}

void PictureDialog::makeCapybara()
{
    CapybaraDialog maker(m_capybara.palette.isEmpty() ? capybaraFor(m_email.trimmed().isEmpty() ? m_name : m_email) : m_capybara, this);
    if (maker.exec() != QDialog::Accepted)
        return;
    m_capybara = maker.look();
    m_picture = maker.picture(Profile::pictureSide());
    m_original = {};
    m_gif.clear();
    m_gifSource.clear();
    m_problem->hide();
    refresh();
}

QByteArray PictureDialog::cropGif(const QByteArray &gif, const QRectF &source, int side, qsizetype maxBytes)
{
    QList<GifEncoder::Frame> frames = GifEncoder::read(gif);
    if (frames.size() > kMaxFrames)
        frames.resize(kMaxFrames);
    if (frames.isEmpty())
        return {};
    const QRect area = source.toAlignedRect();
    // Every frame cut the same way; when it is too big to share, every other frame goes (each kept
    // one showing as long as the ones it stands for), until it fits.
    for (qsizetype step = 1;; step *= 2) {
        QList<GifEncoder::Frame> cut;
        for (qsizetype index = 0; index < frames.size(); index += step) {
            int delay = 0;
            for (qsizetype covered = index; covered < std::min(index + step, frames.size()); ++covered)
                delay += frames.at(covered).delayMs;
            cut.append({frames.at(index).image.copy(area).scaled(side, side, Qt::IgnoreAspectRatio, Qt::SmoothTransformation), delay});
        }
        const QByteArray written = GifEncoder::write(cut);
        if (written.isEmpty() || written.size() <= maxBytes || cut.size() <= 1)
            return written;
    }
}

bool PictureDialog::cropFrom(const QImage &image, const QByteArray &gifSource)
{
    PictureCropDialog crop(image, Profile::pictureSide(), this);
    if (crop.exec() != QDialog::Accepted)
        return false;
    const QByteArray moving = GifEncoder::isGif(gifSource) && GifEncoder::read(gifSource).size() > 1
                                  ? cropGif(gifSource, crop.sourceRect(), Profile::pictureSide(), core::Presence::kPictureMaxBytes)
                                  : QByteArray();
    m_gif = moving;
    // A moving one shows its own first frame (which then moves); a still one the square as cut.
    m_picture = !moving.isEmpty() ? AvatarPictures::instance().fromBytes(moving) : crop.result();
    return true;
}

void PictureDialog::upload()
{
    const QString path = QFileDialog::getOpenFileName(this, core::L(QStringLiteral("profile.chooseTitle")), QString(),
                                                      core::L(QStringLiteral("profile.pictureFilter"))
                                                          + QStringLiteral(" (*.png *.jpg *.jpeg *.webp *.bmp *.gif)"));
    if (path.isEmpty())
        return;
    const QImage image = Profile::readImage(path);
    if (image.isNull()) {
        m_problem->setText(core::L(QStringLiteral("profile.notAPicture")));
        m_problem->show();
        return;
    }
    m_problem->hide();
    QFile file(path);
    const QByteArray bytes = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    const QByteArray gifSource = GifEncoder::isGif(bytes) ? bytes : QByteArray();
    // Straight on to cropping it; cancelling keeps the picture as it was.
    if (!cropFrom(image, gifSource))
        return;
    m_original = image;
    m_gifSource = gifSource;
    refresh();
}

void PictureDialog::adjust()
{
    // The whole file uploaded here when known, else the picture as kept.
    const QImage source = !m_original.isNull() ? m_original : m_picture.toImage();
    if (cropFrom(source, m_gifSource))
        refresh();
}

void PictureDialog::refresh()
{
    m_preview->show(m_name, m_email, m_picture, Theme::instance().size(QStringLiteral("avatar.picture"), 96), false);
    // Adjust and Remove only when there is a picture to adjust or remove.
    m_adjust->setVisible(!m_picture.isNull());
    m_remove->setVisible(!m_picture.isNull());
}

} // namespace gitease::ui
