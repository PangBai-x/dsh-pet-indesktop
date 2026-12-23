// 截图翻译凭据 Windows 实现（M4-T20）：Credential Manager（advapi32）。
//
// 条目名 `whale-pet-standalone:<ref>`（旧 Python keyring 的 service:username
// 形态），凭据值按 UTF-16LE 存 Blob——与 keyring 写出的形态一致，旧版存过的
// 密钥可以直接读出；读的时候再兜底试一次裸 ref（其他工具可能这么写）。
//
// 失败语义：read 返回空串；write 返回 false（调用方如实提示「未持久化」）；
// remove 幂等。

#include "platform/SecretStore.h"

#include <QString>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincred.h>

namespace pet::secret {
namespace {

const wchar_t kService[] = L"whale-pet-standalone";

QString targetName(const QString &ref) {
    return QString::fromWCharArray(kService) + QStringLiteral(":") + ref;
}

QString readCredRaw(const QString &target) {
    const std::wstring wtarget = target.toStdWString();
    PCREDENTIALW cred = nullptr;
    if (!CredReadW(wtarget.c_str(), CRED_TYPE_GENERIC, 0, &cred) || cred == nullptr)
        return QString();
    QString value;
    if (cred->CredentialBlob != nullptr && cred->CredentialBlobSize > 0) {
        const int chars = int(cred->CredentialBlobSize / sizeof(wchar_t));
        value = QString::fromWCharArray(
            reinterpret_cast<const wchar_t *>(cred->CredentialBlob), chars);
        // keyring 的 Blob 可能不带 NUL 结尾；QString 构造已按 chars 截取。
    }
    CredFree(cred);
    return value;
}

bool writeCredRaw(const QString &target, const QString &value) {
    const std::wstring wtarget = target.toStdWString();
    const std::wstring wvalue = value.toStdWString();
    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = const_cast<LPWSTR>(wtarget.c_str());
    cred.CredentialBlobSize = DWORD(wvalue.size() * sizeof(wchar_t));
    cred.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<wchar_t *>(wvalue.c_str()));
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    cred.Comment = const_cast<LPWSTR>(L"whale-pet screenshot translation secret");
    return CredWriteW(&cred, 0) == TRUE;
}

bool deleteCredRaw(const QString &target) {
    const std::wstring wtarget = target.toStdWString();
    return CredDeleteW(wtarget.c_str(), CRED_TYPE_GENERIC, 0) == TRUE;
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
    const QString primary = readCredRaw(targetName(ref));
    if (!primary.isEmpty())
        return primary;
    return readCredRaw(ref);
}

bool writeSecret(const QString &ref, const QString &value) {
    if (ref.isEmpty())
        return false;
    if (value.isEmpty()) {
        removeSecret(ref);
        return false;
    }
    return writeCredRaw(targetName(ref), value);
}

void removeSecret(const QString &ref) {
    if (ref.isEmpty())
        return;
    deleteCredRaw(targetName(ref));
    deleteCredRaw(ref);  // 兜底清掉裸 ref 形态（若曾由其他工具写入）
}

bool secretPersisted(const QString &ref) {
    if (ref.isEmpty())
        return false;
    return !readSecret(ref).isEmpty();
}

}  // namespace pet::secret
