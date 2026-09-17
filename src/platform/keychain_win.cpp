#include "platform/Keychain.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincred.h>

namespace gitease::platform::keychain {
namespace {

std::wstring targetName(const QString &service, const QString &account)
{
    return QStringLiteral("%1:%2").arg(service, account).toStdWString();
}

} // namespace

bool store(const QString &service, const QString &account, const QByteArray &secret)
{
    std::wstring target = targetName(service, account);
    std::wstring user = account.toStdWString();
    QByteArray blob = secret; // the API wants a writable buffer
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = target.data();
    credential.UserName = user.data();
    credential.CredentialBlobSize = DWORD(blob.size());
    credential.CredentialBlob = static_cast<LPBYTE>(static_cast<void *>(blob.data()));
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteW(&credential, 0) != FALSE;
}

std::optional<QByteArray> read(const QString &service, const QString &account)
{
    const std::wstring target = targetName(service, account);
    PCREDENTIALW credential = nullptr;
    if (!CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &credential))
        return std::nullopt;
    QByteArray secret(static_cast<const char *>(static_cast<const void *>(credential->CredentialBlob)),
                      qsizetype(credential->CredentialBlobSize));
    CredFree(credential);
    return secret;
}

void remove(const QString &service, const QString &account)
{
    const std::wstring target = targetName(service, account);
    CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0);
}

} // namespace gitease::platform::keychain
