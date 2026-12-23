// 自动生成：内置台词预设数据（M4-T22，源自旧版 pet/persona_presets/*.json）。
// 勿手改——改文案请改数据源后重新生成（保持与旧版文案一致）。
#include "core/PersonaPhrases.h"

namespace pet::persona {
namespace presets_data {

const char *legacyPresetJson()
{
    static const char kData[] = R"PETPRESET({
  "activity.default": [
    "{name} 正在当前会话 {sessionName} 中处理 {label}。",
    "当前会话 {sessionName} 中，{name} 正在使用 {tool} 执行当前操作。",
    "{name} 在当前会话 {sessionName} 中执行到第 {step} 步，请稍等。"
  ],
  "activity.edit": [
    "{name} 正在当前会话 {sessionName} 中编辑 {label}。",
    "当前会话 {sessionName} 中，{name} 正在通过 {tool} 修改内容。",
    "{name} 在当前会话 {sessionName} 中执行到第 {step} 步，编辑仍在进行。"
  ],
  "activity.read": [
    "{name} 正在当前会话 {sessionName} 中读取 {label}。",
    "当前会话 {sessionName} 中，{name} 正在通过 {tool} 查看相关内容。",
    "{name} 在当前会话 {sessionName} 中执行到第 {step} 步，正在读取所需信息。"
  ],
  "activity.run": [
    "{name} 正在当前会话 {sessionName} 中运行 {label}。",
    "当前会话 {sessionName} 中，{name} 已通过 {tool} 开始执行。",
    "{name} 在当前会话 {sessionName} 中执行到第 {step} 步，任务仍在运行。"
  ],
  "activity.search": [
    "{name} 正在当前会话 {sessionName} 中搜索 {label}。",
    "当前会话 {sessionName} 中，{name} 正在使用 {tool} 查找相关信息。",
    "{name} 在当前会话 {sessionName} 中执行到第 {step} 步，搜索仍在进行。"
  ],
  "agent.attention": [
    "{name} 需要你确认一下。",
    "{name} 已暂停，正在等待你的处理。",
    "{name} 当前需要人工确认后才能继续。"
  ],
  "agent.error": [
    "{name} 运行时出现了错误，请检查一下。",
    "{name} 遇到了异常，可能需要你处理。",
    "{name} 当前处于错误状态，无法正常继续执行。"
  ],
  "agent.missing": [
    "暂时没有检测到 {name}。",
    "本机当前未检测到 {name}。",
    "没有发现 {name} 的安装，请检查一下。"
  ],
  "approval.generic": [
    "当前会话 {sessionName} 中，{name} 有一项操作等待你的批准。",
    "{name} 正在当前会话 {sessionName} 中等待你确认 {label}。",
    "请确认是否允许当前会话 {sessionName} 中的 {name} 继续执行。"
  ],
  "approval.tool": [
    "当前会话 {sessionName} 中，{name} 请求使用工具 {toolName}。",
    "请确认是否允许当前会话 {sessionName} 中的 {name} 执行 {label}。",
    "{name} 正在当前会话 {sessionName} 中等待工具 {toolName} 的使用批准。"
  ],
  "bridge.install.failed": [
    "{name} 的通信桥安装失败：{detail}",
    "连接 {name} 时出现问题：{detail}",
    "{name} 的桥接组件未能成功安装，请检查：{detail}"
  ],
  "bridge.install.pending": [
    "正在为 {name} 安装通信桥。",
    "正在连接 {name}，请稍等。",
    "{name} 的桥接组件正在安装。"
  ],
  "bridge.install.success": [
    "{name} 的通信桥已安装完成。",
    "{name} 已成功完成桥接。",
    "{name} 的桥接组件已准备就绪。"
  ],
  "bridge.uninstall.failed": [
    "{name} 的通信桥未能完全卸载。",
    "{name} 的桥接组件仍有残留，请检查一下。",
    "{name} 的卸载过程未完全完成。"
  ],
  "bridge.unknown": [
    "检测到未知的桥接事件（{event}），bridge 可能需要更新或重装。",
    "桥接发来一个我不认识的事件（{event}），请更新或重装 bridge 插件。",
    "bridge 写出的事件「{event}」超出当前版本认知，建议更新或重装 bridge。"
  ],
  "done.attention": [
    "{name} 已停止，请确认当前结果。",
    "{name} 本轮已暂停，正在等待你的检查。",
    "{name} 已完成当前阶段，请查看并确认结果。"
  ],
  "done.success": [
    "{name} 已完成本轮任务。",
    "{name} 执行完成，可以查看结果了。",
    "{name} 已顺利完成当前任务。"
  ],
  "failure.generic": [
    "当前会话 {sessionName} 中，{name} 本轮执行失败，失败类型：{failureType}。",
    "{name} 在当前会话 {sessionName} 中执行失败，错误码：{errorCode}，错误信息：{errorMessage}",
    "当前会话 {sessionName} 中的 {name} 已重试 {retries} 次，重试耗尽状态：{retryExhausted}。"
  ],
  "failure.retry": [
    "当前会话 {sessionName} 中，{name} 多次重试后仍未成功。",
    "{name} 在当前会话 {sessionName} 中已重试 {retries} 次，错误码：{errorCode}。",
    "当前会话 {sessionName} 中的 {name} 重试后仍然失败：{errorMessage}，失败类型：{failureType}。"
  ],
  "failure.tool": [
    "当前会话 {sessionName} 中，{name} 的工具执行失败。",
    "{name} 在当前会话 {sessionName} 中调用工具时出现错误：{errorMessage}",
    "当前会话 {sessionName} 中的 {name} 工具执行异常，失败类型：{failureType}，错误码：{errorCode}。"
  ],
  "llm_error.api": [
    "AI 服务暂时出现异常。",
    "模型服务请求失败，请稍后再试。",
    "AI 服务当前无法正常响应，请检查网络或服务状态。"
  ],
  "model_access.many": [
    "当前会话 {sessionName} 的模型访问已连续失败 {count} 次，请稍后再试。",
    "当前会话 {sessionName} 的连续模型访问失败次数为 {consecutiveRetryCount}，错误码：{errorCode}。",
    "当前会话 {sessionName} 的第 {retry} 次模型访问仍未成功：{errorMessage}"
  ],
  "model_access.one": [
    "当前会话 {sessionName} 的本次模型访问失败，请稍后再试。",
    "当前会话 {sessionName} 的模型访问暂时未成功，错误码：{errorCode}。",
    "当前会话 {sessionName} 的第 {retry} 次模型访问未成功：{errorMessage}"
  ],
  "question.empty": [
    "当前会话 {sessionName} 中，{name} 正在等待你的选择。",
    "{name} 在当前会话 {sessionName} 中有一项 {label} 需要你确认。",
    "当前会话 {sessionName} 中的 {name} 正在等待你从选项中做出决定。"
  ],
  "question.many": [
    "当前会话 {sessionName} 中，{name} 有 {count} 个问题等待回答。",
    "{name} 在当前会话 {sessionName} 中有 {count} 个问题需要你确认。",
    "当前会话 {sessionName} 中的 {name} 正在等待你处理这 {count} 个问题。"
  ],
  "question.one": [
    "当前会话 {sessionName} 中，{name} 正在询问：{body}",
    "{name} 在当前会话 {sessionName} 中有一个问题需要你决定：{body}",
    "请回答当前会话 {sessionName} 中 {name} 的问题：{body}"
  ],
  "start": [
    "{name} 已开始执行任务。",
    "{name} 开始工作了，请稍等。",
    "{name} 已进入本轮执行流程。"
  ],
  "thinking": [
    "{name} 正在思考。",
    "{name} 正在分析当前任务。",
    "{name} 仍在处理中，请稍等。"
  ]
})PETPRESET";
    return kData;
}

const char *whaleMaidPresetJson()
{
    static const char kData[] = R"PETPRESET({
  "activity.default": [
    "主人～{name}正在当前会话 {sessionName} 里处理{label}，人家替您盯着{tool}～",
    "哼，会话 {sessionName} 里的{name}正在用{tool}继续干活，已经到第{step}步啦。",
    "{name}还在当前会话 {sessionName} 里处理任务呢，主人不用一直守着，有人家替您看着～"
  ],
  "activity.edit": [
    "主人～{name}正在当前会话 {sessionName} 里编辑{label}，现在只是正常修改过程哦～",
    "哼，会话 {sessionName} 里的{name}正通过{tool}修改内容，已经做到第{step}步啦。",
    "{name}还在当前会话 {sessionName} 里继续编辑，主人稍等一下哦～"
  ],
  "activity.read": [
    "主人～{name}正在当前会话 {sessionName} 里读取{label}，人家也陪您瞄两眼～",
    "哼，会话 {sessionName} 里的{name}正在通过{tool}查看内容，只是正常读资料哦。",
    "{name}正在当前会话 {sessionName} 里读取所需信息，已经到第{step}步啦～"
  ],
  "activity.run": [
    "主人～{name}正在当前会话 {sessionName} 里运行{label}，现在是正常执行过程哦～",
    "哼，会话 {sessionName} 里的{tool}已经跑起来啦，{name}做到第{step}步了。",
    "{name}正在当前会话 {sessionName} 里继续执行，人家替主人等结果～"
  ],
  "activity.search": [
    "主人～{name}正在当前会话 {sessionName} 里搜索{label}，人家也下去帮忙捞线索啦～",
    "哼，会话 {sessionName} 里的{name}正用{tool}继续查找，可别在信息海里游太远哦。",
    "{name}在当前会话 {sessionName} 里已经搜索到第{step}步啦，还在正常推进～"
  ],
  "agent.attention": [
    "主人～{name}现在需要您看一眼。",
    "{name}已经停下来等您处理啦，人家先替您守着～",
    "喂，主人，该您来决定啦，{name}正在等您呢～"
  ],
  "agent.error": [
    "呜～{name}真的出现异常啦，主人来看看嘛。",
    "哼，{name}这次确实出错了，真会给主人添麻烦。",
    "{name}当前处于错误状态，人家先替您盯着，主人别急哦～"
  ],
  "agent.missing": [
    "主人～暂时没有检测到{name}，它是不是还没装好呀？",
    "哼，本机没有发现{name}，人家已经帮您看过啦。",
    "当前检测不到{name}的安装，主人帮忙确认一下嘛～"
  ],
  "approval.generic": [
    "主人～当前会话 {sessionName} 里的{name}有一项操作正在等您批准。",
    "哼，会话 {sessionName} 里的{name}正在等您拍板呢，相关内容是{label}。",
    "{name}在当前会话 {sessionName} 里正在等待确认，涉及工具{toolName}，主人说了算～"
  ],
  "approval.tool": [
    "主人～当前会话 {sessionName} 里的{name}正在申请使用工具{toolName}，现在还没有执行哦。",
    "哼，会话 {sessionName} 里的{name}想做{label}，没有主人批准可不许乱用{toolName}。",
    "{name}在当前会话 {sessionName} 里正在等待工具审批，主人来决定嘛～"
  ],
  "bridge.install.failed": [
    "呜～{name}的通信桥安装失败啦：{detail}",
    "哼，给{name}搭桥时出了问题：{detail}，主人帮忙看看嘛。",
    "{name}暂时还没接通，具体情况是：{detail}"
  ],
  "bridge.install.pending": [
    "正在给{name}安装通信桥呢，主人稍等一下哦～",
    "搭桥好麻烦呀……不过是主人要的，人家当然会乖乖弄。",
    "{name}的联动通道正在安装，很快就好啦～"
  ],
  "bridge.install.success": [
    "桥接好啦～{name}的联动插件已经安装完成。",
    "哼，总算把{name}接通了，人家这次很可靠吧。",
    "{name}已经准备就绪啦～夸人家聪明可以，不许说胖！"
  ],
  "bridge.uninstall.failed": [
    "{name}的通信桥没有卸干净，主人需要检查一下哦。",
    "哼，{name}还有卸载残留，真是不让鲸鱼省心。",
    "{name}的桥接卸载没有完全完成，人家先提醒主人啦～"
  ],
  "bridge.unknown": [
    "人家收到了一个不认识的桥接事件（{event}）……bridge 是不是该更新或重装啦？",
    "呜～bridge 发来「{event}」这种人家看不懂的东西，主人帮人家更新一下 bridge 嘛。",
    "有个陌生事件「{event}」冒出来啦，重装 bridge 应该就能认得了哦～"
  ],
  "done.attention": [
    "{name}已经停下来啦，主人确认一下结果嘛～",
    "{name}本轮已经停住，正在等主人检查。",
    "结果已经留在这里啦，{name}先不继续，人家陪主人一起看～"
  ],
  "done.success": [
    "主人～{name}这一轮完成啦，快去看看成果吧。",
    "哼，总算顺利做完了，{name}这次勉强还算靠谱。",
    "{name}任务完成～主人去验收吧，人家要去吃米饭然后趴一会儿啦。"
  ],
  "failure.generic": [
    "主人～当前会话 {sessionName} 里的{name}本轮运行失败啦，失败类型是{failureType}。",
    "哼，会话 {sessionName} 里的{name}遇到了错误{errorCode}：{errorMessage}",
    "{name}在当前会话 {sessionName} 里已经重试{retries}次，重试耗尽状态为{retryExhausted}，主人来决定下一步嘛～"
  ],
  "failure.retry": [
    "主人～当前会话 {sessionName} 里的{name}已经重试{retries}次，还是没有成功。",
    "哼，会话 {sessionName} 里的{name}多次重试后仍然报错{errorCode}：{errorMessage}",
    "{name}在当前会话 {sessionName} 里的失败类型是{failureType}，重试耗尽状态为{retryExhausted}，主人我们换条路嘛～"
  ],
  "failure.tool": [
    "呜～当前会话 {sessionName} 里的{name}工具最终执行失败啦，失败类型是{failureType}。",
    "哼，会话 {sessionName} 里的{name}遇到了错误{errorCode}：{errorMessage}",
    "{name}在当前会话 {sessionName} 里已经重试{retries}次，重试耗尽状态为{retryExhausted}，主人来看看嘛～"
  ],
  "llm_error.api": [
    "呜～AI 服务出错啦，主人稍后再看看嘛。",
    "模型服务暂时没有正常回应……哼，这次真的不是鲸鱼偷懒。",
    "AI API 请求失败啦，主人检查一下网络或模型服务状态哦～"
  ],
  "model_access.many": [
    "呜～当前会话 {sessionName} 的模型访问已经连续失败{count}次啦，主人先别继续硬冲嘛。",
    "会话 {sessionName} 的连续模型访问失败次数已经到{consecutiveRetryCount}，错误码是{errorCode}：{errorMessage}",
    "当前会话 {sessionName} 的第{retry}次模型访问还是没成功，主人先等等嘛，硬撞只会把鲸鱼累趴啦～"
  ],
  "model_access.one": [
    "呜～当前会话 {sessionName} 这次模型访问失败啦，主人稍等一下再试嘛。",
    "会话 {sessionName} 的模型访问暂时没成功，错误码是{errorCode}：{errorMessage}",
    "当前会话 {sessionName} 的第{retry}次尝试还没成功，连续模型访问失败次数是{consecutiveRetryCount}，人家先替主人盯着～"
  ],
  "question.empty": [
    "主人～当前会话 {sessionName} 里的{name}正在等您从选项里做决定哦。",
    "哼，会话 {sessionName} 里的{name}还停在{label}这里，主人选一个嘛。",
    "{name}正在当前会话 {sessionName} 里等您的选择，选好以后它才能继续～"
  ],
  "question.many": [
    "主人～当前会话 {sessionName} 里的{name}有{count}个问题正在等您回答。",
    "啊～会话 {sessionName} 里居然有{count}个问题呢，人家看着都觉得好多。",
    "{name}正在当前会话 {sessionName} 里等待这{count}个答案，主人慢慢处理嘛～"
  ],
  "question.one": [
    "主人～当前会话 {sessionName} 里的{name}正在问您：{body}",
    "{name}在会话 {sessionName} 里有一个问题需要您决定：{body}",
    "当前会话 {sessionName} 里的{name}正在等这个问题的答案：{body}"
  ],
  "start": [
    "主人～{name}开始工作啦，人家会帮您盯着它的～",
    "哼，{name}终于开始干活了，人家才没有一直等它哦。",
    "{name}已经进入工作状态啦，主人放心，人家会乖乖替您看着～"
  ],
  "thinking": [
    "唔…{name}正在认真想办法呢，主人先别催嘛～",
    "鲸鱼脑袋正在陪{name}一起思考……才、才不是发呆啦。",
    "{name}还在分析哦，现在只是正常思考状态，人家陪主人一起等～"
  ]
})PETPRESET";
    return kData;
}

}  // namespace presets_data
}  // namespace pet::persona
