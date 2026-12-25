#include "core/AuthorAccounts.h"

namespace pet::authors {

QList<Account> accounts() {
    // 4.4.61：账号换成机主自己的；上游只保留原作者的 GitHub 并明确标注「原作者」。
    // 第二个 BiliBili 按机主口径留空——不占一行。抖音按机主要求不做链接。
    return {
        {QStringLiteral("BiliBili"), QStringLiteral("@367752855"),
         QUrl(QStringLiteral("https://space.bilibili.com/367752855")), QString()},
        {QStringLiteral("抖音"), QStringLiteral("@64694387318"), QUrl(), QString()},
        {QStringLiteral("GitHub"), QStringLiteral("@PangBai-x"),
         QUrl(QStringLiteral("https://github.com/PangBai-x")), QString()},
        {QStringLiteral("GitHub"), QStringLiteral("@MerZlin"),
         QUrl(QStringLiteral("https://github.com/MerZlin")), QStringLiteral("原作者")},
    };
}

QString platformLabel(const Account &account) {
    return account.note.isEmpty() ? account.platform
                                  : QStringLiteral("%1（%2）").arg(account.platform, account.note);
}

}  // namespace pet::authors
