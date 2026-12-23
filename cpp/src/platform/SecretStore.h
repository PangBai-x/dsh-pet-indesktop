#pragma once

#include <QString>

/// 截图翻译凭据的存取（移植自旧 Python `pet/screen_capture/translation_secrets.py`）。
///
/// 密钥纪律：**绝不进 config.json**——只存系统钥匙串：
/// - Windows：Credential Manager（CredWriteW/CredReadW/CredDeleteW，advapi32），
///   条目名 `whale-pet-standalone:<ref>`（与旧 Python keyring 的
///   `service:username` 形态一致，旧版存过的密钥可以直接读出来）；
/// - Linux/macOS：进程内内存兜底桩（`writeSecret` 恒返回 false = 未持久化，
///   由设置页如实显示「仅在本次运行有效」；真实钥匙串实现随 T9-3 补）。
///
/// `ref` 是 `translate.<供应商实例 id>.secret`（见 `secretRefFor`）。
namespace pet::secret {

/// 该条目的钥匙串引用名；空 id 返回空串（按「没有凭据」处理）。
QString secretRefFor(const QString &instanceId);

/// 读凭据：钥匙串优先，其次进程内存兜底；没有返回空串。
QString readSecret(const QString &ref);

/// 写凭据；返回是否已持久化到系统钥匙串（false = 仅本次运行有效）。
/// 空值视为清除（与 readSecret 口径一致）。
bool writeSecret(const QString &ref, const QString &value);

/// 清除凭据（钥匙串 + 内存）。
void removeSecret(const QString &ref);

/// 该凭据是否真的躺在系统钥匙串里（内存兜底不算持久化）。
bool secretPersisted(const QString &ref);

}  // namespace pet::secret
