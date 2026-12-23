#pragma once

#include "core/MemoryTrim.h"

#include <memory>

namespace pet {

/// 构造当前平台的进程操作实现：Windows = Win32（OpenProcess/psapi/toolhelp32），
/// 其它平台 = `supported()==false` 的桩（`trimWorkingSets` 直接回「只支持 Windows」）。
std::unique_ptr<TrimApi> createPlatformTrimApi();

}  // namespace pet
