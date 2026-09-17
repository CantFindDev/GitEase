// libsecret (GLib) first: GLib headers use "signals" as a name, which Qt defines as a macro.
#include <libsecret/secret.h>

#include "platform/Keychain.h"

namespace gitease::platform::keychain {
namespace {

const SecretSchema *schema()
{
    static const SecretSchema instance = {
        "org.gitease.GitEase.Credential",
        SECRET_SCHEMA_NONE,
        {
            {"service", SECRET_SCHEMA_ATTRIBUTE_STRING},
            {"account", SECRET_SCHEMA_ATTRIBUTE_STRING},
            {nullptr, SecretSchemaAttributeType(0)},
        },
    };
    return &instance;
}

} // namespace

bool store(const QString &service, const QString &account, const QByteArray &secret)
{
    const QByteArray serviceUtf8 = service.toUtf8();
    const QByteArray accountUtf8 = account.toUtf8();
    const QByteArray label = QStringLiteral("%1 (%2)").arg(service, account).toUtf8();
    GError *error = nullptr;
    const gboolean stored = secret_password_store_sync(schema(), SECRET_COLLECTION_DEFAULT, label.constData(),
                                                       secret.constData(), nullptr, &error,
                                                       "service", serviceUtf8.constData(),
                                                       "account", accountUtf8.constData(), nullptr);
    if (error)
        g_error_free(error);
    return stored;
}

std::optional<QByteArray> read(const QString &service, const QString &account)
{
    const QByteArray serviceUtf8 = service.toUtf8();
    const QByteArray accountUtf8 = account.toUtf8();
    GError *error = nullptr;
    gchar *password = secret_password_lookup_sync(schema(), nullptr, &error,
                                                  "service", serviceUtf8.constData(),
                                                  "account", accountUtf8.constData(), nullptr);
    if (error)
        g_error_free(error);
    if (!password)
        return std::nullopt;
    QByteArray secret(password);
    secret_password_free(password);
    return secret;
}

void remove(const QString &service, const QString &account)
{
    const QByteArray serviceUtf8 = service.toUtf8();
    const QByteArray accountUtf8 = account.toUtf8();
    GError *error = nullptr;
    secret_password_clear_sync(schema(), nullptr, &error,
                               "service", serviceUtf8.constData(),
                               "account", accountUtf8.constData(), nullptr);
    if (error)
        g_error_free(error);
}

} // namespace gitease::platform::keychain
