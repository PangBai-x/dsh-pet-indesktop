// 截图翻译凭据 macOS 实现（M4-T70）：Keychain Services（Security.framework）。
// 条目：kSecClassGenericPassword + kSecAttrService=`whale-pet-standalone` +
// kSecAttrAccount=`translate.<供应商实例>.secret`；与 Windows Credential Manager
// 同 service 口径。Keychain 不可用（如未解锁/拒绝访问）时退化为进程内内存兜底，
// writeSecret 返回 false，设置页如实显示「仅在本次运行有效」。
#include "platform/SecretStore.h"

#include "core/PosixSecrets.h"

#include <QHash>
#include <QString>

#ifdef Q_OS_APPLE
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#endif

namespace pet::secret {
namespace {

QHash<QString, QString> &memoryStore() {
    static QHash<QString, QString> store;
    return store;
}

#ifdef Q_OS_APPLE
CFDictionaryRef makeQuery(const QString &ref, bool returnData) {
    const QByteArray service = posixsecret::serviceName().toUtf8();
    const QByteArray account = ref.toUtf8();
    CFStringRef cfService = CFStringCreateWithCString(
        kCFAllocatorDefault, service.constData(), kCFStringEncodingUTF8);
    CFStringRef cfAccount = CFStringCreateWithCString(
        kCFAllocatorDefault, account.constData(), kCFStringEncodingUTF8);
    const void *keys[] = {kSecClass, kSecAttrService, kSecAttrAccount,
                          kSecReturnData, kSecMatchLimit};
    const void *values[] = {kSecClassGenericPassword, cfService, cfAccount,
                            returnData ? kCFBooleanTrue : kCFBooleanFalse, kSecMatchLimitOne};
    CFDictionaryRef query = CFDictionaryCreate(
        kCFAllocatorDefault, keys, values, 5,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (cfService != nullptr)
        CFRelease(cfService);
    if (cfAccount != nullptr)
        CFRelease(cfAccount);
    return query;
}

QString keychainRead(const QString &ref) {
    if (ref.isEmpty())
        return {};
    CFDictionaryRef query = makeQuery(ref, true);
    if (query == nullptr)
        return {};
    CFTypeRef result = nullptr;
    const OSStatus status = SecItemCopyMatching(query, &result);
    QString value;
    if (status == errSecSuccess && result != nullptr &&
        CFGetTypeID(result) == CFDataGetTypeID()) {
        CFDataRef data = static_cast<CFDataRef>(result);
        const CFIndex length = CFDataGetLength(data);
        if (length > 0 && CFDataGetBytePtr(data) != nullptr)
            value = QString::fromUtf8(reinterpret_cast<const char *>(CFDataGetBytePtr(data)),
                                      int(length));
    }
    if (result != nullptr)
        CFRelease(result);
    CFRelease(query);
    return value;
}

bool keychainWrite(const QString &ref, const QString &value) {
    if (ref.isEmpty())
        return false;
    CFDictionaryRef query = makeQuery(ref, false);
    if (query == nullptr)
        return false;
    const QByteArray secret = value.toUtf8();
    CFDataRef data = CFDataCreate(kCFAllocatorDefault,
                                  reinterpret_cast<const UInt8 *>(secret.constData()),
                                  CFIndex(secret.size()));
    CFMutableDictionaryRef item = CFDictionaryCreateMutableCopy(kCFAllocatorDefault, 0, query);
    if (item != nullptr && data != nullptr) {
        CFDictionarySetValue(item, kSecValueData, data);
        CFDictionarySetValue(item, kSecAttrAccessible,
                             kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly);
        OSStatus status = SecItemAdd(item, nullptr);
        if (status == errSecDuplicateItem) {
            SecItemDelete(query);
            status = SecItemAdd(item, nullptr);
        }
        if (data != nullptr)
            CFRelease(data);
        if (item != nullptr)
            CFRelease(item);
        CFRelease(query);
        return status == errSecSuccess;
    }
    if (data != nullptr)
        CFRelease(data);
    if (item != nullptr)
        CFRelease(item);
    CFRelease(query);
    return false;
}

void keychainRemove(const QString &ref) {
    if (ref.isEmpty())
        return;
    CFDictionaryRef query = makeQuery(ref, false);
    if (query == nullptr)
        return;
    SecItemDelete(query);
    CFRelease(query);
}
#endif

}  // namespace

QString secretRefFor(const QString &instanceId) {
    const QString text = instanceId.trimmed();
    if (text.isEmpty())
        return QString();
    return QStringLiteral("translate.") + text + QStringLiteral(".secret");
}

QString readSecret(const QString &ref) {
    if (ref.isEmpty())
        return QString();
#ifdef Q_OS_APPLE
    const QString keychain = keychainRead(ref);
    if (!keychain.isEmpty())
        return keychain;
#endif
    return memoryStore().value(ref);
}

bool writeSecret(const QString &ref, const QString &value) {
    if (ref.isEmpty())
        return false;
    if (value.isEmpty()) {
        removeSecret(ref);
        return false;
    }
#ifdef Q_OS_APPLE
    if (keychainWrite(ref, value)) {
        memoryStore().insert(ref, value);
        return true;
    }
#endif
    return false;
}

void removeSecret(const QString &ref) {
    if (ref.isEmpty())
        return;
#ifdef Q_OS_APPLE
    keychainRemove(ref);
#endif
    memoryStore().remove(ref);
}

bool secretPersisted(const QString &ref) {
    if (ref.isEmpty())
        return false;
#ifdef Q_OS_APPLE
    return !keychainRead(ref).isEmpty();
#else
    return false;
#endif
}

}  // namespace pet::secret
