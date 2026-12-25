// 截图翻译凭据 Linux 实现（M4-T70）：libsecret / Secret Service（动态解析
// libsecret-1.so.0，无编译期开发包依赖）。schema 以 service + ref 双属性定位，
// 与 Windows Credential Manager 共用 service 名 `whale-pet-standalone`。
// 无 D-Bus 会话 / 无 libsecret / 锁失败时退化为进程内内存兜底，
// writeSecret 返回 false（设置页如实显示「仅在本次运行有效」），绝不假装已持久化。
#include "platform/SecretStore.h"

#include "core/PosixSecrets.h"

#include <QDebug>
#include <QHash>
#include <QLibrary>
#include <QString>

namespace pet::secret {
namespace {

QHash<QString, QString> &memoryStore() {
    static QHash<QString, QString> store;
    return store;
}

constexpr int kDontMatchName = 1 << 1;  // SECRET_SCHEMA_DONT_MATCH_NAME
constexpr int kAttrString = 0;          // SECRET_SCHEMA_ATTRIBUTE_STRING

struct LibSecretApi {
    using SchemaNewFn = void *(*)(const char *, int, ...);
    using SchemaUnrefFn = void (*)(void *);
    using StoreFn = int (*)(void *, const char *, const char *, const char *,
                            void *, void **, ...);
    using LookupFn = char *(*)(void *, void *, void **, ...);
    using ClearFn = int (*)(void *, void *, void **, ...);
    using FreeStrFn = void (*)(char *);
    using FreeErrorFn = void (*)(void *);

    QLibrary lib{QStringLiteral("libsecret-1.so.0")};
    SchemaNewFn schemaNew = nullptr;
    SchemaUnrefFn schemaUnref = nullptr;
    StoreFn store = nullptr;
    LookupFn lookup = nullptr;
    ClearFn clear = nullptr;
    FreeStrFn freeStr = nullptr;
    FreeErrorFn freeError = nullptr;

    bool load() {
        if (schemaNew != nullptr)
            return true;
        if (!lib.load())
            return false;
        schemaNew = reinterpret_cast<SchemaNewFn>(lib.resolve("secret_schema_new"));
        schemaUnref = reinterpret_cast<SchemaUnrefFn>(lib.resolve("secret_schema_unref"));
        store = reinterpret_cast<StoreFn>(lib.resolve("secret_password_store_sync"));
        lookup = reinterpret_cast<LookupFn>(lib.resolve("secret_password_lookup_sync"));
        clear = reinterpret_cast<ClearFn>(lib.resolve("secret_password_clear_sync"));
        freeStr = reinterpret_cast<FreeStrFn>(lib.resolve("secret_password_free"));
        freeError = reinterpret_cast<FreeErrorFn>(lib.resolve("g_error_free"));
        return schemaNew != nullptr && schemaUnref != nullptr && store != nullptr &&
               lookup != nullptr && clear != nullptr && freeStr != nullptr &&
               freeError != nullptr;
    }

    void *schema() {
        static void *s = []() -> void * {
            if (!load())
                return nullptr;
            return schemaNew("org.freedesktop.Secret.Generic", kDontMatchName,
                             "service", kAttrString, "ref", kAttrString,
                             static_cast<const char *>(nullptr));
        }();
        return s;
    }
};

LibSecretApi &api() {
    static LibSecretApi instance;
    return instance;
}

const char *defaultCollection() { return "default"; }

QString keychainRead(const QString &ref) {
    if (ref.isEmpty() || !posixsecret::hasSessionBus() || !api().load())
        return {};
    void *schema = api().schema();
    if (schema == nullptr)
        return {};
    const QByteArray service = posixsecret::serviceName().toUtf8();
    const QByteArray key = ref.toUtf8();
    void *error = nullptr;
    char *password = api().lookup(schema, nullptr, &error, "service", service.constData(),
                                  "ref", key.constData(), static_cast<const char *>(nullptr));
    if (error != nullptr) {
        qWarning() << "libsecret 读取凭据失败";
        api().freeError(error);
    }
    QString value;
    if (password != nullptr) {
        value = QString::fromUtf8(password);
        api().freeStr(password);
    }
    return value;
}

bool keychainWrite(const QString &ref, const QString &value) {
    if (ref.isEmpty() || !posixsecret::hasSessionBus() || !api().load())
        return false;
    void *schema = api().schema();
    if (schema == nullptr)
        return false;
    const QByteArray service = posixsecret::serviceName().toUtf8();
    const QByteArray key = ref.toUtf8();
    const QByteArray secret = value.toUtf8();
    void *error = nullptr;
    const int ok = api().store(schema, defaultCollection(), service.constData(),
                               secret.constData(), nullptr, &error,
                               "service", service.constData(), "ref", key.constData(),
                               static_cast<const char *>(nullptr));
    if (error != nullptr) {
        qWarning() << "libsecret 写入凭据失败";
        api().freeError(error);
    }
    return ok == 1;
}

void keychainRemove(const QString &ref) {
    if (ref.isEmpty() || !posixsecret::hasSessionBus() || !api().load())
        return;
    void *schema = api().schema();
    if (schema == nullptr)
        return;
    const QByteArray service = posixsecret::serviceName().toUtf8();
    const QByteArray key = ref.toUtf8();
    void *error = nullptr;
    api().clear(schema, nullptr, &error, "service", service.constData(),
                "ref", key.constData(), static_cast<const char *>(nullptr));
    if (error != nullptr)
        api().freeError(error);
}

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
    const QString keychain = keychainRead(ref);
    if (!keychain.isEmpty())
        return keychain;
    return memoryStore().value(ref);
}

bool writeSecret(const QString &ref, const QString &value) {
    if (ref.isEmpty())
        return false;
    if (value.isEmpty()) {
        removeSecret(ref);
        return false;
    }
    if (keychainWrite(ref, value)) {
        memoryStore().insert(ref, value);
        return true;
    }
    return false;
}

void removeSecret(const QString &ref) {
    if (ref.isEmpty())
        return;
    keychainRemove(ref);
    memoryStore().remove(ref);
}

bool secretPersisted(const QString &ref) {
    if (ref.isEmpty())
        return false;
    return !keychainRead(ref).isEmpty();
}

}  // namespace pet::secret
