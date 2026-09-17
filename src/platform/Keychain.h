#pragma once

#include <QByteArray>
#include <QString>

#include <optional>

// Internal to the platform library: the OS keychain for each system, one keychain_<os>.cpp compiled in.
// Windows: Credential Manager. macOS: Keychain (Security framework). Linux: Secret Service (libsecret).
namespace gitease::platform::keychain {

bool store(const QString &service, const QString &account, const QByteArray &secret);
std::optional<QByteArray> read(const QString &service, const QString &account);
void remove(const QString &service, const QString &account);

} // namespace gitease::platform::keychain
