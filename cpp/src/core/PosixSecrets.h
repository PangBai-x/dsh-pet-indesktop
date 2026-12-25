#pragma once

#include <QString>
#include <QStringList>

namespace pet::posixsecret {

/// Linux(libsecret) / macOS(Keychain) 凭据存储的纯口径 helper（M4-T70）。
/// 与 Windows Credential Manager 共用 service 名，方便跨变体读取旧密钥。

/// 统一服务名 `whale-pet-standalone`。
QString serviceName();

/// `<service>:<ref>` 形态的条目名（与 Windows Credential Manager TargetName 一致）。
QString keyringTarget(const QString &ref);

/// libsecret 自定义 schema 的键值对（service + ref  two attributes）。
QStringList schemaAttributePairs(const QString &ref);

/// 当前会话是否具备可用的 D-Bus 会话总线（无总线时 libsecret 必然失败）。
bool hasSessionBus();

}  // namespace pet::posixsecret
