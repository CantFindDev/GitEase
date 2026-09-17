#include "platform/Keychain.h"

#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

namespace gitease::platform::keychain {
namespace {

// Owns one Core Foundation object.
template<typename T>
class CFHolder {
public:
    explicit CFHolder(T ref = nullptr) : m_ref(ref) {}
    ~CFHolder()
    {
        if (m_ref)
            CFRelease(m_ref);
    }
    CFHolder(const CFHolder &) = delete;
    CFHolder &operator=(const CFHolder &) = delete;
    T get() const { return m_ref; }
    T *out() { return &m_ref; }

private:
    T m_ref;
};

CFMutableDictionaryRef baseQuery(CFStringRef service, CFStringRef account)
{
    CFMutableDictionaryRef query =
        CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
    CFDictionarySetValue(query, kSecAttrService, service);
    CFDictionarySetValue(query, kSecAttrAccount, account);
    return query;
}

} // namespace

bool store(const QString &service, const QString &account, const QByteArray &secret)
{
    CFHolder<CFStringRef> serviceRef(service.toCFString());
    CFHolder<CFStringRef> accountRef(account.toCFString());
    CFHolder<CFMutableDictionaryRef> query(baseQuery(serviceRef.get(), accountRef.get()));
    SecItemDelete(query.get());

    CFHolder<CFDataRef> data(secret.toCFData());
    CFDictionarySetValue(query.get(), kSecValueData, data.get());
    CFDictionarySetValue(query.get(), kSecAttrAccessible, kSecAttrAccessibleAfterFirstUnlock);
    return SecItemAdd(query.get(), nullptr) == errSecSuccess;
}

std::optional<QByteArray> read(const QString &service, const QString &account)
{
    CFHolder<CFStringRef> serviceRef(service.toCFString());
    CFHolder<CFStringRef> accountRef(account.toCFString());
    CFHolder<CFMutableDictionaryRef> query(baseQuery(serviceRef.get(), accountRef.get()));
    CFDictionarySetValue(query.get(), kSecReturnData, kCFBooleanTrue);
    CFDictionarySetValue(query.get(), kSecMatchLimit, kSecMatchLimitOne);

    CFHolder<CFTypeRef> result;
    if (SecItemCopyMatching(query.get(), result.out()) != errSecSuccess || !result.get())
        return std::nullopt;
    if (CFGetTypeID(result.get()) != CFDataGetTypeID())
        return std::nullopt;
    return QByteArray::fromCFData(static_cast<CFDataRef>(result.get()));
}

void remove(const QString &service, const QString &account)
{
    CFHolder<CFStringRef> serviceRef(service.toCFString());
    CFHolder<CFStringRef> accountRef(account.toCFString());
    CFHolder<CFMutableDictionaryRef> query(baseQuery(serviceRef.get(), accountRef.get()));
    SecItemDelete(query.get());
}

} // namespace gitease::platform::keychain
