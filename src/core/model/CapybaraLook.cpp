#include "core/model/CapybaraLook.h"

namespace gitease::core::Capybara {
namespace {

/// FNV-1a over `key` and then `salt`: stable everywhere, unlike qHash, which is seeded per run.
quint32 stableHash(const QString &key, char16_t salt)
{
    quint32 hash = 2166136261u;
    for (const QChar c : key) {
        hash ^= c.unicode();
        hash *= 16777619u;
    }
    hash ^= salt;
    hash *= 16777619u;
    return hash;
}

/// The entry of `list` that `key` and `salt` land on, or empty for an empty list.
QString picked(const QStringList &list, const QString &key, char16_t salt)
{
    return list.isEmpty() ? QString() : list.at(qsizetype(stableHash(key, salt) % quint32(list.size())));
}

} // namespace

CapybaraLook lookFor(const QString &seed, const Choices &choices)
{
    const QString key = seed.trimmed().toLower();
    return {picked(choices.palettes, key, u'p'), picked(choices.eyes, key, u'e'), picked(choices.mouths, key, u'm'),
            picked(choices.items, key, u'i')};
}

} // namespace gitease::core::Capybara
