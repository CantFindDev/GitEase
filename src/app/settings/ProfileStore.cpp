#include "app/settings/ProfileStore.h"

#include <QSettings>
#include <QUuid>

namespace gitease::app {
namespace {

const QString kOrderKey = QStringLiteral("profiles/order");
const QString kActiveKey = QStringLiteral("profiles/active");
const QString kAskKey = QStringLiteral("profiles/askAtStart");

} // namespace

ProfileStore::ProfileStore(QSettings &settings)
    : m_settings(settings)
{
}

QString ProfileStore::scope(const QString &id)
{
    return QStringLiteral("profiles/") + id + QLatin1Char('/');
}

QStringList ProfileStore::profileKeys()
{
    // Groups (windows, tabs) take their sub-keys along.
    return {QStringLiteral("repositories"), QStringLiteral("windows"), QStringLiteral("tabs"),
            QStringLiteral("github"), QStringLiteral("profile")};
}

QStringList ProfileStore::order() const
{
    return m_settings.value(kOrderKey).toStringList();
}

QList<ProfileRecord> ProfileStore::profiles() const
{
    QList<ProfileRecord> list;
    for (const QString &id : order())
        list.append(profile(id));
    return list;
}

ProfileRecord ProfileStore::profile(const QString &id) const
{
    if (!contains(id))
        return {};
    const QString base = scope(id);
    return {id, m_settings.value(base + QStringLiteral("label")).toString(), m_settings.value(base + QStringLiteral("name")).toString(),
            m_settings.value(base + QStringLiteral("email")).toString()};
}

bool ProfileStore::contains(const QString &id) const
{
    return !id.isEmpty() && order().contains(id);
}

QString ProfileStore::activeId() const
{
    const QString id = m_settings.value(kActiveKey).toString();
    return contains(id) ? id : QString();
}

void ProfileStore::setActiveId(const QString &id)
{
    m_settings.setValue(kActiveKey, id);
}

QString ProfileStore::create(const QString &label, const QString &name, const QString &email)
{
    const QString id = QUuid::createUuid().toString(QUuid::Id128).left(12);
    m_settings.setValue(kOrderKey, order() << id);
    update({id, label, name, email});
    return id;
}

void ProfileStore::update(const ProfileRecord &record)
{
    if (!contains(record.id))
        return;
    const QString base = scope(record.id);
    m_settings.setValue(base + QStringLiteral("label"), record.label.trimmed());
    m_settings.setValue(base + QStringLiteral("name"), record.name.trimmed());
    m_settings.setValue(base + QStringLiteral("email"), record.email.trimmed());
}

void ProfileStore::remove(const QString &id)
{
    QStringList ids = order();
    if (!ids.removeAll(id))
        return;
    m_settings.setValue(kOrderKey, ids);
    m_settings.remove(QStringLiteral("profiles/") + id);
    if (m_settings.value(kActiveKey).toString() == id)
        m_settings.remove(kActiveKey);
}

bool ProfileStore::askAtStart() const
{
    return m_settings.value(kAskKey, true).toBool();
}

void ProfileStore::setAskAtStart(bool ask)
{
    m_settings.setValue(kAskKey, ask);
}

QVariant ProfileStore::value(const QString &id, const QString &key, const QVariant &fallback) const
{
    return m_settings.value(scope(id) + key, fallback);
}

void ProfileStore::setValue(const QString &id, const QString &key, const QVariant &value)
{
    if (value.isNull())
        m_settings.remove(scope(id) + key);
    else
        m_settings.setValue(scope(id) + key, value);
}

QString ProfileStore::ensureProfile()
{
    if (order().isEmpty()) {
        const QString id = create(QString(), QString(), QString());
        // What one person saved before profiles existed becomes the first profile's own.
        const QStringList all = m_settings.allKeys();
        for (const QString &group : profileKeys()) {
            for (const QString &key : all) {
                if (key == group || key.startsWith(group + QLatin1Char('/'))) {
                    m_settings.setValue(scope(id) + key, m_settings.value(key));
                    m_settings.remove(key);
                }
            }
        }
        setActiveId(id);
    }
    if (activeId().isEmpty())
        setActiveId(order().first());
    return activeId();
}

} // namespace gitease::app
