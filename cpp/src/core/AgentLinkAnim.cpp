#include "core/AgentLinkAnim.h"

namespace pet::agentlink {

namespace {

const QStringList &mainNames()
{
    static const QStringList names{QStringLiteral("写代码"), QStringLiteral("吃Token")};
    return names;
}

const QStringList &breakNames()
{
    static const QStringList names{QStringLiteral("轻快记录"), QStringLiteral("漂浮踏步")};
    return names;
}

const QStringList &mainKeywords()
{
    static const QStringList keys{QStringLiteral("代码"), QStringLiteral("工作"),
                                  QStringLiteral("写"), QStringLiteral("打字"),
                                  QStringLiteral("敲")};
    return keys;
}

const QStringList &breakKeywords()
{
    static const QStringList keys{QStringLiteral("记录"), QStringLiteral("踏步"),
                                  QStringLiteral("伸懒腰")};
    return keys;
}

const QStringList &failKeywords()
{
    static const QStringList keys{QStringLiteral("失败"), QStringLiteral("冒烟"),
                                  QStringLiteral("晕"), QStringLiteral("倒下"),
                                  QStringLiteral("昏"), QStringLiteral("扑街"),
                                  QStringLiteral("求救"), QStringLiteral("哭了"),
                                  QStringLiteral("委屈")};
    return keys;
}

QStringList pickExactOrKeyword(const QStringList &acts, const QStringList &exact,
                               const QStringList &keywords)
{
    QStringList out;
    for (const QString &name : exact) {
        if (acts.contains(name))
            out.append(name);
    }
    if (!out.isEmpty())
        return out;
    for (const QString &act : acts) {
        for (const QString &kw : keywords) {
            if (act.contains(kw)) {
                out.append(act);
                break;
            }
        }
    }
    return out;
}

}  // namespace

QString nextLinkAnim(const QStringList &acts, int *seq)
{
    QStringList main = pickExactOrKeyword(acts, mainNames(), mainKeywords());
    QStringList brk = pickExactOrKeyword(acts, breakNames(), breakKeywords());
    if (main.isEmpty() && brk.isEmpty())
        main = acts;
    if (main.isEmpty() && brk.isEmpty())
        return {};
    const int n = seq != nullptr ? ++(*seq) : 1;
    if (!brk.isEmpty() && n % 3 == 0)
        return brk[(n / 3 - 1) % brk.size()];
    if (!main.isEmpty())
        return main[(n - 1) % main.size()];
    return brk[(n - 1) % brk.size()];
}

QString pickFailAnim(const QStringList &acts)
{
    for (const QString &kw : failKeywords()) {
        for (const QString &act : acts) {
            if (act.contains(kw))
                return act;
        }
    }
    return {};
}

}  // namespace pet::agentlink
