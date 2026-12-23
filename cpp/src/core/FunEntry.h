#pragma once

#include <QString>

namespace pet {
namespace funentry {

/// 内置彩蛋头像文件（`<assetsDir>/big_blue_fat_fish/ojingjing.jpg`）。
QString builtinAvatarPath(const QString &assetsDir);

/// 解析彩蛋素材路径（M4-T29，旧版 `fun_image_popup.resolve_fun_asset`）：
/// - 空 → fallback；
/// - 绝对路径：存在则原样，缺失回退 fallback；
/// - 相对路径：先按 `<assetsDir>/<value>` 找，再按仓库根（assetsDir 的上一级，
///   兼容旧版存成 `assets/...` 的相对值）找，都不存在回退 fallback。
QString resolveFunAsset(const QString &value, const QString &assetsRoot,
                        const QString &fallback);

/// 趣味弹窗图片目录（旧版 `popup_image_paths` 口径）：空/失效回退内置彩蛋池
/// `big_blue_fat_fish`；相对路径按上面的规则解析；失败后再按目录 basename
/// 尝试内置 assets 根下同名目录。
QString resolveImageDir(const QString &value, const QString &assetsRoot);

}  // namespace funentry
}  // namespace pet
