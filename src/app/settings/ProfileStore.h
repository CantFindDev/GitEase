#pragma once

#include <QList>
#include <QString>
#include <QVariant>

class QSettings;

namespace gitease::app {

/// One profile as the picker shows it: what it is called (Work, School), and the name and email its
/// snapshots are saved with.
struct ProfileRecord {
    QString id;
    QString label; ///< "Work"; empty shows the name instead
    QString name;
    QString email;

    /// What the picker and the menus call this profile.
    QString shownName() const { return label.isEmpty() ? name : label; }
};

/// The profiles on this computer (docs/08), Netflix-style: each has its own name, email, picture,
/// connections and projects. Their settings live under `profiles/<id>/` in QSettings: everything
/// that belongs to one person's work (recent projects, open windows, GitHub account, picture) is
/// read through that scope (AppSettings::setProfileScope, RecentReposStore::setScope).
class ProfileStore {
public:
    explicit ProfileStore(QSettings &settings);

    /// Every profile, in the order they were made.
    QList<ProfileRecord> profiles() const;
    /// The profile `id`, or one with an empty id when there is none.
    ProfileRecord profile(const QString &id) const;
    bool contains(const QString &id) const;

    /// The profile in use; empty before ensureProfile ran.
    QString activeId() const;
    void setActiveId(const QString &id);

    /// Makes a profile and returns its id.
    QString create(const QString &label, const QString &name, const QString &email);
    /// Saves the label, name and email of `record.id`.
    void update(const ProfileRecord &record);
    /// Forgets the profile `id` and everything kept for it.
    void remove(const QString &id);

    /// Whether the picker shows at start. On until Settings turns it off.
    bool askAtStart() const;
    void setAskAtStart(bool ask);

    /// One of the profile's own settings (`key` as AppSettings names it, e.g. "github/login").
    QVariant value(const QString &id, const QString &key, const QVariant &fallback = {}) const;
    void setValue(const QString &id, const QString &key, const QVariant &value);

    /// Makes sure there is a profile and an active one. The first time, everything saved before
    /// profiles existed (recent projects, open windows, GitHub account, picture source) moves into
    /// it, so nothing is lost. Returns the active id.
    QString ensureProfile();

    /// Where every per-profile key of `id` lives: "profiles/<id>/".
    static QString scope(const QString &id);
    /// The keys that belong to one profile rather than to the whole app.
    static QStringList profileKeys();

private:
    QStringList order() const;

    QSettings &m_settings;
};

} // namespace gitease::app
