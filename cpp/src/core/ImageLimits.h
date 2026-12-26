#pragma once

namespace pet {

/// 旧版 `DEFAULT_ALLOCATION_LIMIT_MB`（pet/qt_image_limits.py）。
constexpr int kDefaultAllocationLimitMb = 1024;

/// 提高 QImageReader 的单图内存分配上限（旧版 `apply_image_allocation_limit`）：
/// 只升不降——当前上限 <=0（无限制）或已 >= 目标时原样返回；返回调用前的旧值。
int applyImageAllocationLimit(int limitMb = kDefaultAllocationLimitMb);

}  // namespace pet
