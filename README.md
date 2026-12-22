# dsh-pet-indesktop

<p align="center">
  <a href="https://github.com/PangBai-x/dsh-pet-indesktop/releases"><img alt="版本" src="https://img.shields.io/github/v/release/PangBai-x/dsh-pet-indesktop?label=%E7%89%88%E6%9C%AC&color=blue"></a>
  <a href="https://github.com/PangBai-x/dsh-pet-indesktop/releases"><img alt="总下载" src="https://img.shields.io/github/downloads/PangBai-x/dsh-pet-indesktop/total?label=%E6%80%BB%E4%B8%8B%E8%BD%BD&color=brightgreen"></a>
  <a href="https://github.com/PangBai-x/dsh-pet-indesktop"><img alt="Stars" src="https://img.shields.io/github/stars/PangBai-x/dsh-pet-indesktop?style=social"></a>
  <a href="https://github.com/PangBai-x/dsh-pet-indesktop/blob/main/LICENSE"><img alt="License" src="https://img.shields.io/github/license/PangBai-x/dsh-pet-indesktop?color=orange"></a>
  <a href="https://github.com/PangBai-x/dsh-pet-indesktop"><img alt="Repo size" src="https://img.shields.io/github/repo-size/PangBai-x/dsh-pet-indesktop"></a>
  <a href="https://github.com/PangBai-x/dsh-pet-indesktop/issues"><img alt="Issues" src="https://img.shields.io/github/issues/PangBai-x/dsh-pet-indesktop"></a>
  <img alt="平台" src="https://img.shields.io/badge/%E5%B9%B3%E5%8F%B0-Windows%20%7C%20macOS%20%7C%20Linux-8A2BE2">
  <img alt="动画素材" src="https://img.shields.io/badge/%E5%8A%A8%E7%94%BB-dynamic%20animations-ff69b4">
</p>

一个基于 **Python + PySide6** 的独立桌面宠物。项目脱离 DSH 运行时，提供透明无边框、置顶、可拖动、角色切换、动画播放、系统托盘和可选 AI 对话能力。

> **fork 说明（2026-11-23，v4.4.0-whale.1）**
>
> 本仓库是 `MerZlin/dsh-pet-indesktop` v4.4.0 的 fork（remote `upstream`，只 fetch 不 merge），
> 作为 DSH 原生桌宠的瘦壳使用。**「音乐」功能域已整体摘除**（歌词显示 / 音乐自动唱歌 /
> 播放器启动联动 / SMTC·WinRT 采样，fork 设计稿 D27）：本文档中涉及右键「音乐」子菜单、
> 「显示与音乐」标签、歌词与播放器路径设置的段落**在 fork 中不适用**（设置页标签为
> 「显示」）。差异台账见本仓 `docs/fork-deltas.md`。
>
> **v4.4.0-whale.8（2026-11-26）**：本地 AI 配置面整体出局——API 列表 / 模型与连接 /
> 深度思考与联网 / 生成参数 / 记忆 / 场景扮演、旧版聊天设置对话框与本地联网搜索全部删除；
> DSH 是唯一大脑（人格、记忆、模型、工具都在 DSH 侧）。保留 DSH 连接、通知、朗读、外观、
> TTS、文件解读与视觉（本地例外）。DSH 连接口令改存系统钥匙串、请求带桌宠客户端标识、
> 保存连接后聊天服务即时重建；一键拉起的 `dsh web` 默认端口与连接地址统一为 3080。
>
> **v4.4.0-whale.10（2026-11-26）**：**「光标隐藏时自动穿透」整体退役**（连带 20Hz 光标探测与可见性闸门，配置键读取即丢弃）；「全屏时鼠标穿透」与「全屏时自动隐藏」同开时改为**隐藏优先**（D50 修正 whale.9 的穿透优先）；whale.9 保留项：录音「开始」连按两下防误触、「不出现在截屏/录屏」（Windows 捕获排除，与直播捕获同开时行内警告）。
>
> **v4.4.0-whale.11（2026-11-27，D51）**：按用户口径做了一轮**瘦身**——删「生小肥鱼」
> 多开入口（内部 slot 机制保留，主宠可恢复、子宠配置仍可读）、「快捷启动」菜单域、
> 「黄金回旋」点击玩法、「点击显示余额」与 DeepSeek 余额查询/自动刷新整块能力、
> 「随桌宠启动 dsh 服务」及其自启目标两行（右键菜单的手动启动入口保留），以及
> 「灵动岛 / 直播捕获 / 跨屏」三张**功能卡**（设置行与岛本体保留）。本文档中涉及这些
> 入口的段落**在 fork 中不适用**；差异台账见本仓 `docs/fork-deltas.md`。
>
> **v4.4.0-whale.12（2026-11-27，D52）**：**灵动岛整体退役**——删除 `pet/island/` 整包、
> 系统/GPU/网络采样器、游戏帧率采集（含随包的 PresentMon 后端与构建门）、灵动岛聊天
> 与隐藏气泡重定向、撞岛物理接线，以及设置页「桌面组件」域与全部岛设置行。设置页从
> 11 域减为 10 域；`dynamic_island.*` / `island_metrics` / `game_fps_*` 等配置键读取即丢弃。

> **v4.4.0-whale.13（2026-11-27，D53）**：① 功能页徽标把「需要 DSH」的功能从「联网」改为
> 「对接」（抽签/查天气这类本地联网仍写「联网」）；② 功能卡拨动后立刻标「待重启生效」，
> 说明条点名「关掉语音输入后 F9/F10/F11 要重启才失效」；③ DSH 连接口令加眼睛按钮（明文/
> 密文切换）；④ 「念出回复」统一覆盖 AI 对话 / 文件解读 / 截图提问 / 看看屏幕（视觉管线
> 的回复也进同一个完成订阅）；⑤ TTS 配置迁 DSH 插件 tts row（供应商链 + `/pet/v1/tts` +
> 内容哈希缓存 + 档级闸门），桌宠只留本地 TTS 兜底并标注「DSH 已连接时优先 DSH」。
>
> **v4.4.0-whale.14（2026-11-28，D54）**：① **发声渠道收口**——语音设置拆成
> 「语音合成」（新开关「使用插件的语音合成」：开 = 优先插件合成、失效退本地；
> 关 = 只用本地）与「本地语音引擎」（只剩 edge 与 Windows 自带）两张卡；豆包 /
> MiMo 本地引擎与 DSH 合成的本地覆盖项退役（音色/供应商/凭据全在 DSH 插件 tts row）。
> ② **右键菜单「点外部自动关闭」**——桌宠右键与托盘菜单加应用级兜底：按下落在菜单
> 树外或切到别的程序即收整棵菜单树（半透明无边框链路下 Qt 的 popup 抓取不可靠）。
>
> **v4.4.0-whale.15（2026-11-28，D55）**：**菜单「点外部自动关闭」真机生效**——
> whale.14 的应用级过滤器只看得见本进程的点击，点桌面/别的程序的事件不进本进程、
> 且只有弹窗可见时应用本就处于失活态（无跳变即无事件），真机上两个主场景全盲。
> 补 **WH_MOUSE_LL 低级鼠标钩子兜底**：菜单打开期间装、全关即卸（Show/Hide 事件
> 自愈复核）；按下落在可见菜单的原生窗口之外 → 收全部菜单，点击本身照常放行
> （不吞点击、不改其他程序行为）；只在真实 windows QPA 下装钩子（offscreen 测试
> 永不装）。真机注入式探针验证：点桌面自动关 / 点菜单内保持打开 / 钩子装卸干净。
>
> **v4.4.0-whale.16（2026-11-28，D56）**：① **右键菜单弹出卡顿根修**——每菜单
> 一个应用级过滤器是二次方税（菜单树 ~17 个 QMenu，构建期每事件最多过 17 个
> 过滤器，单次构建 38K 次过滤调用），重构为**进程级单例守卫**并合并钩子的
> Show/Hide 自愈触发；实测菜单重建 139ms → 24ms（6 倍），低于可感知阈值。
> ② **「以管理员权限运行」开关**（设置 → 常规 → 应用启动，默认关、重启生效）：
> 启动时弹管理员授权确认，拒绝则本次照常降级运行；诚实口径——提权不等于防误杀，
> 被 360/反作弊误报时请在其信任区加白并提交申诉；提权期间普通权限窗口拖放文件
> 进桌宠会失效。
>
> **v4.4.0-whale.17（2026-11-28，D57）**：① **「以管理员权限运行」的授权被拒绝时
> 取消本次启动**（退出码 2，日志与启动器留痕）——不再降级为普通权限运行；下次启动
> 开关还开着会再次询问。② **重置按钮合一**：删除「重置本宠设置…」「重置全局设置…」，
> 改为单一「重置设置…」（每宠偏好与全局设置一起恢复默认；确认框写清保留项与
> "位置回默认落位"）。③ 侧栏重置按钮下方新增**配置导出/配置导入**（并排一行）：
> 导出整份 `config.json` 为 JSON；导入只接受本应用认识的配置键（未知键忽略、
> 版本号永不导入），覆盖同名项前二次确认，导入后运行中的桌宠自动应用新值。④ 真机实测发现 ShellExecuteW
> "runas" 的提权子进程**不继承调用方环境变量**——提权防环标记由环境变量改走命令行
> 参数（`--dsh-pet-elevation-attempted`），UAC 关闭的系统上不再可能无限循环拉起。
>
> **v4.4.0-whale.18（2026-11-29，D58）**：**agent 联动恢复桌面端优先**（D41 的「桌面端
> 出局」范围修正为只限 DSH 连接侧，联动域回归上游语义）：在线判定候选端口恢复
> `19387`（DSH 桌面端固定端口）+ 端口全不通时以「桌面端进程在跑」兜底判在线
> （只读进程枚举，不含任何拉起/注册表逻辑）；桥接插件的安装面恢复包含 desktop
> profile——修复「桌面端开着、桌宠联动却一直显示离线」。DSH 桌面端仍不作为宿主、
> 不被拉起、不装 pet-suite（连接侧裁定不变）。
>
> **v4.4.0-whale.19–.21（2026-11-29，D67–D69）**：**B 站直播弹幕表达侧**——桌宠新增
> `pet/live_relay.py`（三窗增量轮询、轮询即在线心跳 + P0>P1>P2 输出仲裁器），
> 弹幕/谢礼回复经头顶气泡分源呈现（来源徽标 + 三套出厂配色；合并窗/合并毫秒/
> 三色配置在插件 live row）；朗读队列（`ChatReplyReader`）带来源与优先级，正在播
> 不打断。顺带根治 quick_chat 切角色的悬垂引用（D68：worker 过继 QApplication +
> deleteLater，conftest 的 `gc.freeze()` 拐杖摘除）。
>
> **v4.4.0-whale.22（2026-12-01，D78）**：① **项目默认端口 3080→3001**
> （`harness_launcher.DEFAULT_PORT` / `DshSettings` 默认 base_url / agent_link 探活候选同步；
> 3080 = 上游 `dsh web` 原生默认，实测常被 DSH 桌面端等外部服务抢占——抢到后桌宠
> `/pet/v1` 吃 405；harness 的复用候选也不再探测 3080，避免把「打开浏览器」指到别人的
> 服务上）；存量配置里恰为旧默认 `http://127.0.0.1:3080` 的 `chat.dsh.base_url`
> 一次性迁移到 3001（显式改过的地址不动）。② 桌宠系统托盘/右键「启动 dsh web 界面」
> 改 **「打开 DSH 界面」**——打开桌宠所连接的 DSH 地址（`chat.dsh.base_url`，可能来自
> WinServer/非默认端口），**不再拉起本机 web 服务**；连接未启用/浏览器打不开显式提示。
> 启动脚本 `scripts/start-whale.*` 同步 `--port 3001`。
>
> **v4.4.0-whale.23（2026-12-01，D80）**：**AI 聊天窗的会话名与 DSH 一致**——
> 开窗拉历史时同时消费插件 `/pet/v1/sessions` 回传的 `title`（优先 DSH 实时投影，
> 用户在 DSH 里改名后下次开窗同步；读不到回退「鲸鱼娘｜档名｜入口名」规范标题），
> 写进本地只读缓存的 `custom_title`，头部/侧栏首帧显示同一串（如
> 「鲸鱼娘｜default｜桌宠·对话」），不再用首条消息/「新会话」派生名。DSH 是真相，
> 本地缓存绝不回写（红线 6）；标题缺失时保留上次缓存，不伪造名字。
>
> **v4.4.0-whale.24（2026-12-01，D81）**：**截图提问 / 看看屏幕切 DSH 视觉
> + 首轮模型落点**——两条视觉管线原先仍走本地 provider（whale.8 后本地无
> 可用密钥，实测 401「Authentication Fails」）：`chat.dsh.enabled` 时改走
> DSH（`pet-shot`/`pet-screen` 会话 + 图片附件协议，多轮第二句起纯文本、
> 历史在 DSH 会话），未连 DSH 保留本地兜底；插件在会话创建/老会话首次
> 解析时用 `session/selectModel` 落档/链首模型（`agent.model.select` 只对
> 下一轮生效，首轮会撞宿主默认路由 → `MISSING_CREDENTIAL`）；回合失败
> `turn/end{reason:error}` 改显式 `error` 帧并携带宿主 message/code（原先
> 桌宠只显示「空回复」）。
>
> **v4.4.0-whale.25（2026-12-01，D82）**：**主动识屏也切 DSH 视觉 + 探活有界
> 短窗**——① `pet/proactive` 与「看看屏幕」接同一缝：`chat.dsh.enabled` 时先按
> 原每日额度 `consume_budget()`，再走 `ask_about_screen_via_dsh(entry='pet-screen')`，
> 本地 provider 只在未连 DSH 时兜底（冒泡/代次/陪伴记忆/熔断语义全不变）；
> ② `harness_launcher.is_running` 改非阻塞 connect + select 有界短窗（本机回环
> 丢包形态 100ms/端口，原 500ms），联动四候选探活 ~0.4s 而非 2.0s——D78 加
> 第 4 个候选后正好撞上监视器 worker 停止的 2.0s join 截止，全量跑稳定复现
> 「worker 退出超时」。
>
> **v4.4.0-whale.26（2026-12-01，D83）**：**视觉模型配置归 DSH 插件，桌宠设置不再
> 有本地视觉开关**——截图提问 / 看看屏幕 / 主动识屏三个入口的模型由
> DSH「设置 → 鲸鱼娘 → 聊天配置 → 聊天模型 → 视觉模型」单独配置；桌宠侧删除
> 「视觉模型复用聊天模型」开关与视觉模型/地址/Key 三行，未连 DSH 的本地兜底恒
> 跟随聊天模型（`ProviderConfig.vision_*` 旧字段仅保留存量配置往返）。
>
> **v4.4.0-whale.27（2026-12-02，D85）**：**热键反馈气泡补回 legacy 单窗拓扑**——
> 语音输入的 `_voice_bubble` / `_voice_bubble_hold` 与 live 的 `_present_live_reply`
> 原先只取 overlay 壳（legacy 拓扑恒为 None ⇒ 按录音/发送热键没有任何提示）；
> 新增 `AppShell._bubble_host()` 拓扑无关访问器（overlay 壳优先、legacy 退主窗
> PetWindow），三处调用改走该宿主，行为逐位不变。
>
> **v4.4.0-whale.28（2026-12-02，D86）**：① **语音输入回答气泡**——`reply_ready`
> 信号接线，气泡按时长给上限（4s + 300ms/字，8s–180s）且**语音播完才收**
> （`VoiceChimeService.on_speech_finished` 通道空闲回报 + 文本匹配/无提醒占用/
> 气泡归属三道安全闸）；② **语音总开关**——语音页「使用插件的语音合成」改名
> 「**语音**」升格总开关（新键 `voice_enabled`，默认开）：关 = 报时/朗读/节日/
> 待办/抽签/回复/语音输入/直播朗读统一静音（点击/提示音效不受影响）；
> ③ **功能页去重**——天气/抽签/节日提醒/语音四张卡改 `pinned` 恒激活（功能页
> 13→9 张），开关唯一落点归各自设置页。本文档中「使用插件的语音合成」行名与
> 功能页四张可停用卡的段落在 fork 中不适用。
>
> **v4.4.0-whale.29（2026-12-02，D87）**：**设置页任务分页 + 互动收口 + 截图翻译
> 官方 API**——常规/AI/自动化/语音/功能全部改为页内任务标签；「鼠标穿透」设置行
> 删除（配置键与托盘/右键入口保留，唯一开关在菜单）；「锁定位置」移入
> 「互动 · 定位」；「文件识别」独立侧栏域删除、并入「功能」（侧栏 10→9 域）；
> 截图翻译新增百度通用文本 + 阿里云机器翻译官方链（密钥走钥匙串；两家都未配置
> 才回退聊天模型，已配置失败显式报错不静默换链）。本文档中「鼠标穿透」设置行、
> 「文件识别」独立页的段落在 fork 中不适用。
>
> **v4.4.0-whale.30（2026-12-02，D88）**：**功能页去重 + 自动化收口**——待办提醒
> 卡删除（`pinned` 恒激活），待办设置移入「功能 · 待办提醒」；主动识屏四组移入
> 「功能 · 主动识屏」（自动化只剩 Agent 联动 + 文案与台词）；**「免打扰」整块退役
> 并入「全屏时自动隐藏」**（同开时普通提醒先攒着、退出全屏统一汇报；审批/提问/
> 报错不受影响；`quiet_also_on_fullscreen` 键退役，`pet/settings_quiet.py` 删除）。
> 本文档中「免打扰」设置段与「自动化与联动 → 待办提醒」的段落在 fork 中不适用。
>
> **v4.4.0-whale.31（2026-12-03，D89）**：**功能开关再收口**——删「语音输入」「AI 对话」两张功能卡：前者三热键本身就是入口（没绑键就没有入口），后者本地模型配置已删、恒开；「AI 与对话 → DSH 连接」整组移到「功能」页签；「文件解读」激活卡移入「文件识别」页签；「主动识屏」页签改名「看看屏幕」，并把看看屏幕/主动识屏两张激活卡一并放进去——看看屏幕关掉时主动识屏开关不可选，功能模块页不再重复给主动识屏开关。**D89 修订**：主动识屏只留一个开关，「开启主动识屏」设置行退役，「看看屏幕」页签的「主动识屏」功能卡同时管激活与行为（批量开启/关闭也同步）。
>
> **v4.4.0-whale.32（2026-12-03，D90）**：**设置页三收口**——① 语音输入热键（F9/F10/F11）改为**默认不绑定**，要用手动设键；② 保存语义改为**只有点「保存并退出」才写盘**，直接关窗（X / Esc）丢弃本次改动、不写盘也不弹框（此前关窗会自动整表写回，用户改一半退出也会被保存）；③ 删除设置页顶部「点击直接定位」跳转条与它的页尾留白；④ 主动识屏模块未激活时其设置行**照常列出**（此前勾了开关却看不到任何设置，要重启后才出现），保存时完整写回。正文中涉及「关窗即保存」「页内跳转条」「跳转条留白」的段落在本 fork 中不适用。
>
> **v4.4.0-whale.33（2026-12-04，D91）**：**设置页二级大收口**——① **AI 编程助手提示音整体退役**（设置行、运行期播放、内置音效与生成脚本全删，旧配置里的音效键读入即丢弃）；② **侧栏新一级域「DSH 连接」**（连接 / 通知与朗读 / 对话窗口 / 直播弹幕四页签，原「AI 与对话」的系统通知、念出回复、对话窗口与功能页的直播弹幕开关全部迁入，该域退役）；③ **侧栏新一级域「Agent 联动」**（Agent 联动模块卡 + 文案风格与模板 + 自定义台词，原「自动化与联动」退役）；④ **「功能模块」页退役**——「勾选的功能重启桌宠后生效」说明条与「全部开启 / 全部关闭」按钮删除，六张模块卡全部挂到各自业务域（系统工具 → 常规·窗口与系统），「功能」域只剩待办提醒 / 看看屏幕 / 文件识别 / 截图翻译；侧栏 9 域 = 常规 / 桌宠 / 互动 / 菜单 / 功能 / DSH 连接 / Agent 联动 / 语音 / 更新。正文中涉及「AI 与对话」「自动化与联动」「功能模块页」「全部开启/全部关闭」「编程提示音」的段落在本 fork 中不适用。
> **v4.4.0-whale.34（2026-12-04，D92）**：① **「语音」域改名「TTS」并收口**——只保留 TTS 自身配置（语音合成总开关 + 本地语音引擎/音色/凭据）；**语音报时与节日提醒**整组搬进「功能」域两个新页签（功能域 = 待办提醒 / 看看屏幕 / 文件识别 / 截图翻译 / 语音报时 / 节日提醒）；设置页页签栏改**流式换行**（720 最小宽下 6 个页签自动排两行，不再裁切）。② **截图翻译改成有序供应商链**——不再有「主用服务 / 失败换另一家」两个开关，改成「添加供应商」+ 上移/下移/移除，列表顺序就是优先级（排前面的先试、失败换下一家）；旧配置的主用与回退设置会自动迁移。正文中涉及「语音设置页」「主用翻译服务」「失败后换另一家」的段落在本 fork 中不适用。
> **v4.4.0-whale.35（2026-12-04，D93）**：**截图翻译的供应商改成「可重复添加的实例卡」**——①「添加供应商」下拉里始终列着百度通用文本翻译 / 阿里云机器翻译通用版，加过一家也不消失（用户可能有多个账号）；② 每加一家多一张卡，标题按位置编号（「供应商 1 · 百度」「供应商 2 · 阿里云」「供应商 3 · 百度」），上移/下移后自动重编号，列表顺序仍是优先级；③ 每个账号有自己的应用编号与密钥（密钥按实例 id 存系统钥匙串，调顺序不会串；移除一张卡时它的密钥在保存那一刻才删）；④ 旧配置（每种服务一家、主用 + 失败换另一家）会自动迁移成实例列表。正文中涉及「每种服务只能配一家」「主用翻译服务」的段落在本 fork 中不适用。
> **v4.4.0-whale.36（2026-12-04，D94）**：① **截图翻译卡片文案与密钥交互收口**——供应商卡标题写服务全称（「供应商 1 · 百度通用文本翻译」），卡内两行直接写 `appid` / `key` 且不带说明；「清除」按钮删除，密钥框预填已存值（打码）并带一个 👁 明文开关：填入新值保存即替换、清空保存即删除、没动过则完全不动。② **TTS 不再显示未启用的展开项**——非当前引擎的「X（未启用）[展开]」折叠行与它的字段一起从界面消失，换引擎时当前引擎平铺。正文中涉及「展开另一家引擎的参数」「留空保存不变」「点清除按钮删密钥」的段落在本 fork 中不适用。
> **v4.4.0-whale.37（2026-12-04，D95）**：① **截图翻译两行对齐**——`appid` 与 `key` 两行的输入框左右边缘对齐、等宽右对齐（此前 key 行是堆叠行，标题独占一行、输入框掉到下一行，看起来像坏掉）；眼镜按钮改为输入框内右侧的行内图标，不再额外占一格。② **桌宠右键「工具与帮助」退役两项**——「DeepSeek Harness」子菜单（打开 DSH 界面 / 重启服务 / 停止服务）与「夸克网盘下载」从桌宠右键移除：桌宠基本不会和 dsh 装在同一台机器上，本机拉起/重启 DSH 服务没有意义；打开 DSH 界面仍保留在**托盘右键**菜单里。老布局里残留的这两项会被自动跳过，不需要手动清理。
> **v4.4.0-whale.38（2026-12-04，D96）**：**「系统工具」模块开关删除，回收内存默认可用**——Harness 退役后这个模块只剩右键「回收内存」一个入口，一张「重启桌宠才生效」的开关卡已经没有任何可停用的东西，于是整卡退役、模块改为恒激活：右键「回收内存」永远在（Windows 上），设置页「常规 · 窗口与系统」只剩窗口旗标类偏好。托盘「打开 DSH 界面」同时改由构建能力决定（不再是这个模块的门）。
> **v4.4.0-whale.39（2026-12-04，D97）**：**AI 对话聊天框有了朗读按钮和语音输入**（与 DSH Web 端一致）——① 每条助手回复的动作行（「复制」旁边）多一个 🔊：点一次念这条，**再点同一条即停止**，点另一条会先停旧的再念新的，念完自动复位；② 输入框发送键左边多一个 🎤：点一次开始录音、再点结束并转写，录音中旁边出现 ✕（取消并丢弃这段），到 60 秒上限整段丢弃并说明；③ **转写结果只填进输入框、不会自动发送**（还要能改），走 DSH 的纯转写端点、不占用会话。没有连 DSH 时这两颗按钮不出现（不摆点了必然失败的按钮）；关窗会立刻停掉录音与朗读。
> **v4.4.0-whale.40（2026-12-04，D98）**：**跨端朗读不再重复合成、白花 token**——DSH Web 点过 🔊 的那条回复，桌宠再点同一条会命中同一个缓存而不是重新合成。两处对齐：① Web 的切段改为与桌宠逐句一致（原先 Web 把多句聚合成 500 字段、桌宠逐句 80 字，段不同则服务端缓存键不同）；② 朗读请求带上本窗会话 id，配合 DSH 插件的档级 TTS 绑定，与 Web 同一档算出同一个音色缓存键。通话中换窗、排队、播放被接管都不会把会话 id 弄丢；没有 DSH 连接或没配档绑定时行为完全不变。
> **v4.4.0-whale.41（2026-12-04，D103）**：**AI 对话的会话列表变成「桌宠四个入口在 DSH 里的真会话」，按档分组**——① 侧栏每条分组是一个**档**（最近用过的排最上面），组内列出这个档的**功能**：AI 对话 / 看看屏幕 / 截图提问 / 文件解读；QQ、直播是别的通道，不进来；悬停看完整标题；② 插件里换了档，桌宠这边跟着换到新档的会话，记录以 DSH 为准整页覆盖（连「新档还是空的」也覆盖，不再出现标题是新档、内容还是旧档）；③ 打开哪条就拉哪条的真历史，**并且可以直接接着聊**——在「看看屏幕」里打字就进看看屏幕那条会话，不是一律进 AI 对话；④ 会话由 DSH 按档创建和管理，桌宠这边的新建/删除/清空/改名在连上 DSH 后停用并说明原因。
>
> **v4.4.0-whale.42（2026-12-04，D109）**：**侧栏按档分组不再解析会话标题**——插件给每个档分配独立工作区文件夹后，DSH 会话标题只剩功能名（如「鲸鱼娘｜桌宠·对话」），档名由映射行的 `slotName` / `slotId` 独立回传；用户在 DSH 里改过标题也不影响分组。老会话/老映射仍能从旧标题中段读出档名。
>
> **v4.4.0-whale.43（2026-12-05，D123）**：**废弃代码清理（无功能变化）**——把历次退役后留在代码里的空壳清掉，功能与界面逐位不变：① 删掉「一键拉起 dsh web」的整条启动链（找命令 / 拉起 / 就绪等待 / 停止 / 重启 / 自拉起收口，约 920 行）——whale.37 之后托盘与右键都已没有拉起服务的入口，这段代码走不到，`harness_launcher.py` 只留探活（1265 → 161 行）；② 删掉歌词气泡专用的「标题优先 + 锁宽 + 锁高」模式（音乐随 whale.1 摘除后没有任何调用方）；③ 删掉 33 个全仓零引用的函数（含随 `http_util.py` 一起删的 2 个）与若干孤儿常量、无人 import 的 `http_util.py` 本体、灵动岛订阅留下的空方法，以及只剩字节码残留的 `pet/island/`、`pet/music/` 两个空目录；④ 把约 40 处仍把已退役功能（灵动岛 / 歌词 / 余额 / 提示音 / 豆包·MiMo / 光标自动穿透）说成现行行为的注释改成与代码一致。正文中涉及「桌宠拉起 / 重启 / 停止 DSH 服务」的段落在本 fork 中不适用。
>
> **v4.4.0-whale.44（2026-12-05，D124）**：**桌宠本地 LLM 路径整体删除（兑现「不保留本地 provider 回退」）**——whale.8 删掉本地 AI 配置面之后，本地 provider 只剩空转：配置面早没了，`chat.providers` 骨架 / `PromptBuilder` / 本地视觉请求 / 本地密钥迁移仍每次读配置时解析一遍，未连 DSH 时视觉 / 截图翻译 / 文件解读还会去走一条只会 401 的死路。现在：① 删 `pet/chat/providers.py`、`pet/chat/prompt.py`，`ChatSettings` 只剩「启用 + DSH 连接」；② 看看屏幕 / 截图提问 / 主动识屏 / 文件解读在未连接 DSH 时**当场说清楚**（同一句「还没连接 DSH：请先到「设置 → DSH 连接」打开「启用 DSH 原生后端」」；主动识屏属后台功能，不打扰桌面，只记一条日志并跳过，不扣额度、不计熔断）；截图翻译一家供应商都没添加时提示「要先添加翻译服务」，不再拿聊天模型兜底；③ 存量配置里的 `chat.providers` / `chat_api_*` / 旧系统提示词等退役键读入即丢弃、保存时从磁盘清掉（此前明文 API Key 会一直留在配置文件里）；④ 连带删三个早已没有主人的机制：碰撞世界的「静态成员」接口（灵动岛退役后只剩测试在用）、气泡的 WORD JOINER「金额短语防拆」换行、TTS 设置的 `hidden_when` 字段开关。正文中「AI 与对话 → 模型与连接 → 填 API Key」等上游本地模型章节在本 fork 中**整体不适用**（含兜底）。
>
> **v4.4.0-whale.45（2026-12-05，D126）**：**文件解读改走 `pet-files` 入口**——此前桌宠把解读请求发进 AI 对话的 `pet-ai` 会话，插件为文件解读单列的「桌宠·文件识别」会话一直空着。现在`chat_provider_for` 支持入口覆盖，文件解读固定走 `pet-files`。注意：**「文件解读」入口需要先在插件设置页绑定档**（D22：未绑入口 = 不可用），未绑时桌宠会原样提示插件返回的原因。
>
> **v4.4.0-whale.46（2026-12-05，D128）**：**侧栏与 DSH 保持一致 + 语音遇到死会话自愈**——① 侧栏只列 DSH 映射里**真实存在**的会话：在 DSH 里删掉的档 / 会话，桌宠这边立刻消失（本地缓存文件仍留在磁盘，不删用户数据）；映射一条都不剩时侧栏空着并说明，不再拿旧缓存充数；当前会话被删会自动切到该入口现在的存活会话。② 建新档后语音发送失败的真因是插件映射指向了一条 DSH 里已不存在的会话（`prompt-failed: session not found`），插件不校验映射、桌宠拿着死 id 一直 500；现在桌宠识别这个错误后自动重置该入口会话（插件 D122 的两段式确认一次走完）并重发一次，不再需要「先打开一次 AI 对话窗口」。
>
> **v4.4.0-whale.47（2026-12-06，D135）**：**全项目一致性排查收口（无功能变化）**——① 删 `pet/context_menus/shared.py` 里 `QUARK_PAN_URL` 的转发导入与 `pet/updater.py` 的同名常量（D95 右键退役夸克网盘后的遗留；`REPO_URL` 的转发仍被 `registry.py` 使用，保留）；② `pet/features.py`、`pet/weather/menu.py` 三处仍把已摘除的音乐模块当现状的注释改掉（D27）；③ `tests/test_pack_download.py` 的两条失败类用例把重试数打桩为 2——产品级 10 次断流重试是为 GitHub 链路抖动设计的，不是这两条用例的被测对象；打桩后全量少等约 75 秒，产品重试策略不变。本文档中没有段落因本版失效。
>
> **v4.4.0-whale.48（2026-12-13，R26）**：**主动唤醒的桌宠半（推翻 D7「主动搭话不做」）**——在 DSH 插件设置「鲸鱼娘 → 聊天配置 → 主动唤醒」里勾选的桌宠对话，隔一阵她会主动说一句：调度与生成都在 DSH（唯一大脑），桌宠只加一个**取件器** `pet/proactive_inbox.py`（常驻线程，`chat` 模块 ∧ DSH 启用双闸；插件那边有桌宠对话开着时 5 秒取一次、没开时 60 秒问一次「开了没」），取到就冒头顶气泡（徽标「主动搭话」）并按「念出回复」开关朗读。**不新增任何桌宠设置**（红线 8），**不恢复上游的 `pet/proactive/` 主动搭话模块**（那个名字现在是「主动识屏」）；聊天窗不动（红线 6）——不写本地历史、不往开着的窗里插话，重开窗时从 DSH 拉的历史里能看到她这句。朗读按这条对话所属档的 TTS 配置（见下一版 whale.49）。**本文档中「主动搭话」相关的上游描述在本 fork 中仍整体不适用**（本版做的是插件侧主动唤醒的呈现，不是上游那套桌宠自言自语）。
> **v4.4.0-whale.49（2026-12-13，R24 追加）**：**所有出声按所属档的 TTS 链**——用户口径：「只要和发声有关，都按所属档走：档没绑 TTS = 合成链逐个（各自音色）→ Edge 兜底 → 文本；档绑了 TTS = 档内顺序（各自音色）→ Edge 兜底 → 文本」，链在 DSH 插件里。桌宠这一侧改了三件事：① **每条合成请求都带归属**——有对话的带会话（「念出回复」的自动朗读此前一律不带，档里配的 TTS 被整个跳过，只有聊天窗手动「朗读」带了）、只知道入口的带入口（识屏回复、主动消息）、报时 / 节日 / 待办 / 自言自语这类没有对话的按桌宠主对话**当前绑定的档**；② **连着 DSH 时先问插件**——本地缓存文件名改由插件按「档的 TTS 配置 + 文本」算的键决定，换档、换音色、供应商恢复之后都不会再播旧声音，本地 edge / Windows 语音的旧缓存不再抢在插件前面（改前两个档说同一句话会互相命中、念出对方的音色）；③ **插件给了结论就停**——档关了语音生成、整条链连 Edge 兜底都失败、没配供应商且兜底未开，桌宠只出文字并留痕，不再退本地引擎出声（那等于绕过用户在插件里的设置）。设置页的报时 / 节日「立即试听」同理（以独立进程 `python -m pet --settings` 打开时，那个进程的合成链此前根本没有 DSH 这一环，一并补上）。DSH 整个连不上时本地引擎照常兜底（既有设计，未改）；自言自语的本地预缓存台词（默认关）在连着 DSH 时让路。**不新增任何桌宠设置**（红线 8）。需配合插件同轮改动（合成接口认入口、档关闭语音回 403、缓存键跟实际出声的环）并重启 DSH Web。
>
> **v4.4.58（2026-12-17，R23 追加）：AI 对话连 DSH 不再卡界面，会话按 DSH 地址隔离**——用户口径：「即便 DSH 地址是错的，也不该出现卡死现象。DSH 地址如果填错的，打开 AI 对话应该里面是空的」「DSH 地址换成其他的有效地址，里面应该是 127.0.0.1:3001 的对话消失，变成新地址里的对话」。① **不卡 GUI**：此前打开聊天窗在 GUI 线程同步 `list_sessions → resolve_session → fetch_history`（`REQUEST_TIMEOUT=30s`；Windows 回环拒绝每次约 2 秒），DSH 没起时窗口十几秒无响应。现在新增 `pet/chat/dsh_sync.py`：后台线程预取、GUI 线程回放（未预取只显式报错、绝不补发网络）；换档探测在后台跑，`send_message` 等探测完成再自动续发。② **按地址隔离**：`ChatSession` 新增持久化字段 `dsh_base_url`（仅非空落盘，旧本地文件格式不变）；DSH 降级/离线时只认当前地址的缓存（`_get_session` / `_refresh_sessions` / `_load`），当前地址无缓存则显式空态「DSH 未连接，暂时没有对话 + 失败原因」，不再拿旧地址缓存充数；改地址会作废旧投影与在飞同步；磁盘缓存一律不删。③ 旧缓存没有 `dsh_base_url`：升级后需成功连一次当前地址由同步补标，之后同地址离线才显示该地址缓存。经典聊天窗（`chat_ui_style=classic`）与快速对话气泡不参与投影，未改。

> **v4.4.59（2026-12-17，R23 追加）：fork 作为独立应用，与上游版同机并存互不干扰**——用户口径：「如果安装过上游的版本，他就会覆盖安装，我想让咱们这个项目单独作为一个，不要和其他的有冲突，互不干扰」。① **安装身份**：Inno Setup 两个 WebM 变体改用全新 AppId（`{{e35c4f78-1581-45c6-be60-f875cab84a40}}` / `{{b68dac08-41b9-49af-9755-787d0de4e6a0}}`），安装目录改 `%LOCALAPPDATA%\Programs\whale-pet-standalone-<variant>`（`AppendDefaultDirName=no`：用户选中的目录即最终安装目录，不再追加子目录），显示名 `Whale Pet (WebM Chat)` / `Whale Pet (WebM)`，快捷方式/卸载项/发布者独立；装 fork 不再覆盖上游，上游装/卸也不动 fork。② **运行时隔离**：打包数据目录改 `%APPDATA%\whale-pet-standalone-<variant>`（配置/会话/单实例锁/日志），自启注册表值名与 macOS LaunchAgent Label 独立，系统钥匙串凭据服务名改 `whale-pet-standalone`，onefile 运行目录归属标记独立；独立版首次启动为全新配置，不继承旧共享目录/上游配置。③ 卸载清理扫描同时覆盖 `dsh-pet-standalone*` 与 `whale-pet-standalone*`，避免误删对方仍在用的全局 Agent 联动；更新器改按 fork 安装包资产名选择；三端构建与工作流同步改用 `whale-` 产物名。
> **v4.4.60（2026-12-17，R23 追加）：卸载先停运行中的桌宠，并可选保留 / 彻底清理配置**——用户口径：「上游卸载时，如果桌宠当时是打开状态，会导致安装目录卸载不干净。咱们这个项目应该避免这个事情。卸载时检测是否在运行，如果在运行先停止再卸载，卸载时可选是否保留用户配置。不保留的话要清理干净，包括app缓存、开机自启、凭据、agent联动的插件或文件等」。① **卸载前停进程**：`packaging/dsh-pet.iss` 新增 `InitializeUninstall` → `StopRunningApp`（`tasklist /FI` 检测当前变体 exe 是否运行 + `taskkill /F /T /IM` 结束多开 / 设置页 / 子进程树，轮询等待退出）；仍杀不掉（如桌宠提权运行而卸载器未提权）则提示先退出并中止卸载，不在占用状态删出半残目录。② **保留 / 彻底清理可选**：`usUninstall` 询问是否保留个人配置（`/PURGE=1` 直接彻底清理、`/PURGE=0` 直接保留、交互默认「是」保留、静默卸载默认保留）；保留时照旧只清自启项 / Claude hooks / DSH 桥接插件（数据目录与凭据保留）；彻底清理追加 `--uninstall-cleanup --purge`：删当前变体数据目录 `%APPDATA%\whale-pet-standalone-<variant>`、系统钥匙串本产品命名空间凭据（DSH 口令 / 翻译 Key 等）、产品临时缓存（`%TEMP%\dsh-pet`、`dsh-pet-thumbs`、`dsh-pet-updates`）、无其他实例用联动时的 `%APPDATA%\dsh-pet-bridge` 事件目录；只清自己变体，不碰上游与其他 fork 变体（符号链接 / junction 不跟随）。③ **留痕**：保留配置写数据目录 `uninstall-cleanup.log`；彻底清理写 `%TEMP%\whale-pet-uninstall-cleanup.log`（数据目录已删不复活）。版本 `4.4.59`→`4.4.60`。
> **v4.4.94（2026-12-23，R32 追加）：C++（Qt 6.12）重构 M3c-2——本地 OCR 与「看看屏幕 / 截图提问」**——用户口径：「继续」（M3c-1 收尾后按路线图推进 M3c-2；M3c 至此全部完成；只重构桌宠，旧 Python 版与插件未动）。① **本地 OCR** `cpp/src/core/OcrService.*`：进程内 ONNXRuntime C++ 1.32.0（NuGet `microsoft.ml.onnxruntime.1.32.0.nupkg`，CPU-only）加载 `resources/rapidocr_models` 的 `PP-OCRv6_det_small.onnx` / `ch_ppocr_mobile_v2.0_cls_mobile.onnx` / `PP-OCRv6_rec_small.onnx`；逐项复刻 RapidOCR 0.x 前/后处理（缩放边界 2000/30、竖向补边、Det 限长 736 双线性 + `(v/255−0.5)/0.5` BGR→NCHW、DB 后处理 阈值 0.3→2×2 膨胀→8 邻接连通域→凸包+旋转卡壳最小外接矩形→box_score≥0.5→unclip 1.6→缩回原图→sorted_boxes 按 y 分行行内按 x、透视裁剪、高/宽≥1.5 逆时针 90°、Cls 192×48 >0.9 判 180° 翻转、Rec CTC 贪心解码 + rec 元数据内嵌字符表 18710 项）；`score<0.5` 或空文本丢弃；不引入 OpenCV/NumPy/Python；`recognize` 同步 / `recognizeAsync` 单线程池 / `probe` / `shutdown`；每次识别栈上构造并析构 `OcrEngine`（`DisableCpuMemArena` + 1–2 线程 + 关自旋）。② **文本后处理/模型解析/提示词**：`ocr::readingLines`/`readingOrder`/`joinInline`/`renderText` 对齐旧 Python `ocr.py`；`resolveModelDir`（显式 > `DSH_PET_OCR_MODEL_DIR` > exe 旁 `resources/rapidocr_models` > 向上 8 级 > cwd）与缺件人话文案；`buildLookUserText`/`buildScreenCaptureUserText` 对齐旧 Python `vision.py`（前台应用「进程名 | 标题」、OCR 附注、含角色名的身份提示）。③ **看看屏幕 / 截图提问**：热键 `look_screen`/`screen_capture`（替换占位气泡）、右键与托盘「看看屏幕」「截图提问」→ 截主屏 `grabWindow(0)` → 气泡「让我看看…」/「让我看看这张图…」6000ms → 本地 OCR → 附 `screenshot.png` 图片附件 + OCR 文本发 DSH（入口 `pet-screen`/`pet-shot`）→ 成功气泡 `max(4000,min(12000,字数×150))` + 投喂 `ReplySpeechReader`（不进对话窗，红线 6）；DSH 未启用/忙/4s 限流/截屏或 OCR 失败/空回复/非 completed/流失败全部显式气泡。④ **构建/许可**：CMake `0.9.0`→`0.9.1` + `PET_ONNXRUNTIME_ROOT`（默认 `F:/onnxruntime/1.32.0`）+ 随包拷 `onnxruntime.dll`（20.6 MB）/ `onnxruntime_providers_shared.dll`；`THIRD_PARTY_NOTICES.md` 新增第 10 节 ONNXRuntime（MIT）+ 部署目录 `ONNXRuntime-LICENSE.txt` / `ONNXRuntime-ThirdPartyNotices.txt`。⑤ **验证**：新 `pet_cpp_m3c2_tests` 11 passed；`pet_cpp_tests` 35 passed / 1 skipped；`pet_cpp_voice_tests` 8 passed / 1 skipped；`pet_cpp_m3b_tests` 12 passed / 1 skipped；`pet_cpp_m3b2_tests` 11 passed / 1 skipped；`pet_cpp_m3c1_tests` 13 passed；`--self-test` **91 PASS**（源码离屏 385 ms + `build/deploy` 真实平台 0.9.1）；部署目录 178 MB（直接更新 `build/deploy`）；ruff 净；Python 全量并行 372 文件 / 7508 用例 **7493 passed / 0 failed / 15 skipped / 0 errors**（241.0 s）。⑥ **版本/文档**：桌宠 `4.4.93`→`4.4.94`（C++ 工程 `0.9.0`→`0.9.1`；未打包、未发 Release）；新增 `docs/PR-REPORT-CPP-REWRITE-M3C-2-4.4.94-2026-12-23.md`（登记 INDEX）、台账 R32 追加、`cpp/README.md` 路线图 M3c-2 ✅ / M3c 完成。
> **v4.4.93（2026-12-23，R32 追加）：C++（Qt 6.12）重构 M3c-1——主动播报与唤醒（报时 / 节日提醒 / 每日一签 / 主动唤醒取件）**——用户口径：「继续吧，之后打包就还用deploy，删除m3b1、m3b2」（M3b-2 收尾后按路线图推进 M3c；M3c 拆 M3c-1 主动播报与唤醒 + M3c-2 OCR；部署目录以后直接更新 `build/deploy`，不再建 `deploy-m3bN` 副本；只重构桌宠，旧 Python 版与插件未动）。① **语音报时** `core/Chime.*`：对齐旧 Python `voice_chime.py`——六种节奏（整点/每30/每15/每5/每分钟/自定义时间点）、`isChimeMinute`/`nextChimeInSeconds`/`chimeSlot`/`chimeIndexInDay`、中文口播「现在是上午九点整」/「现在上午九点05分」与气泡「现在下午 15:45」、台词库中文 120/英文 96（音色 `zh` 前缀选库，自定义整体替换）、64 位 LCG + Fisher–Yates 按日期确定性洗牌、气泡 8000ms。② **节日提醒** `core/Festival.*` + `FestivalCalendar.*` + `FestivalTables.h`：46 项（中国 14 + 24 节气 + 西方 8；清明 `qingming` 带 `solar_term`+`cn`；不含感恩节/小年）；农历/节气用 `lunar-python` 一次性生成 1900–2100 查表（春节表 + 农历年信息表 + 节气日表，运行期零依赖）；复活节 Anonymous Gregorian、母亲节/父亲节 nthWeekday；命中排序 中国→节气→西方→同类按名；提醒时间 1..6 次 09:00–21:00 均分或自定义时间点；文案池 中国/节气 `QUOTES_CN`、西方公有领域+电影+游戏+歌曲、自定义追加；`buildFestivalText`「今天是X、Y。文案」、槽位 `YYYY-MM-DDTHH:MM` 与启动补提醒 `YYYY-MM-DD#startup`、无节日文案。③ **每日一签** `core/Divination.*`：48 支签、档位 `上上/上/中平/下` 权重 4/18/56/22、`splitmix64` 日种子、同一天同一支、一轮 48 天不重复、走满重开；状态 `{date,quote_id,hint_date,drawn[]}` 清洗落盘；「抽签中...」→ 等通道空闲 → 静 2.8s 揭签（气泡〔档〕签题+四句+解签 + 按开关播报）；点击提示一天一次。④ **调度与接线** `core/ProactiveScheduler.*`：20s tick 统一驱动报时/节日（槽位去重，同分钟只播一次；节日语音时让位报时；启动补提醒不双播）；通道忙时只留最新一条待播每 500ms 重试不叠音；手动入口「报时一下 / 今日节日 / 抽支签」（右键 + 托盘，报时/节日无视总开关，抽签受 `divination_enabled` 门控）。⑤ **主动唤醒取件（R26）**：`DshClient::claimProactive`（`POST /pet/v1/proactive/claim` → `{ok,enabled,items:[{id,text,createdAt,entry,slotId}]}`，空 text 丢弃）；插件 `enabled` 5s 快轮询/否则 60s 慢轮询、失败退避 ×2 封顶 ×20、成功归 1；取到件冒气泡 8000ms + 按「念出回复」投喂 `ReplySpeechReader`（聊天窗不动，红线 6）。⑥ **配置/设置页**：`Config` 新增旧 Python 同名平铺键 `voice_chime_*`/`festival_reminder_*`/`festival_custom_quotes_*`/`divination_*`（缺省/脏值/越界容错）；设置页新增「主动播报（报时 / 节日 / 抽签）」分组；`PetWindow` 右键与托盘新增三项手动入口。⑦ **验证**：新 `pet_cpp_m3c1_tests` **13 passed**；`pet_cpp_tests` 35 passed / 1 skipped；`pet_cpp_voice_tests` 8 passed / 1 skipped；`pet_cpp_m3b_tests` 12 passed / 1 skipped；`pet_cpp_m3b2_tests` 11 passed / 1 skipped；`--self-test` **86 PASS**（源码离屏 + `build/deploy` 真实平台 0.9.0，部署直接更新 `build/deploy`，`deploy-m3b1`/`deploy-m3b2` 已删）；ruff 净；Python 全量并行 372 文件 / 7506 用例 **7491 passed / 0 failed / 15 skipped / 0 errors**（224.2 s）。⑧ **版本/文档**：桌宠 `4.4.92`→`4.4.93`（C++ 工程 `0.8.0`→`0.9.0`；未打包、未发 Release）；新增 `docs/PR-REPORT-CPP-REWRITE-M3C-1-4.4.93-2026-12-23.md`（登记 INDEX）、台账 R32 追加、`cpp/README.md` 路线图拆 M3c-1 ✅ / M3c-2 待做。
> **v4.4.92（2026-12-23，R32 追加）：C++（Qt 6.12）重构 M3b-2——本地 edge TTS 兜底**——用户口径：「继续」（M3b-1 提交推送后按路线图收尾 M3b 最后一块；只重构桌宠，旧 Python 版与插件未动）。① **EdgeTts 协议移植**：`core/EdgeTts` 对齐 Python `edge_tts` 7.3.1——WSS 地址动态参数（`ConnectionId`/`Sec-MS-GEC`/`Sec-MS-GEC-Version=2-143.0.3650.75`）、`Sec-MS-GEC v2` 令牌（CS64 + 改造 SHA-256 逐行移植 `drm.py`，4 组 Python 时间戳向量锁定）、请求头 `Pragma`/`Cache-Control`/`Origin`/`User-Agent`/`Accept-Language`/`Cookie: muid=…`；`QWebSocket::open(QNetworkRequest)` 实测可带自定义头，`setProxy(NoProxy)` **直连绕开本机系统代理**（旧 Python 版历史坑）；文本帧 `Path:speech.config` + `Path:ssml`、二进制帧 2 字节大端头长 + `Path:audio`/`Content-Type: audio/mpeg` + mp3、`turn.end` 收口；控制字符清洗、XML 转义、SSML、超 4096 字节分片多轮拼接、无音频/不可播/未知帧显式失败。② **重试/回落/缓存**：每候选音色 2 次×1.5s、主音色失败退默认 `zh-CN-XiaoxiaoNeural`、单次 12s 看门狗（最坏 ≈52.5s < 兜底 60s）；`tts-cache/edge-<sha256>.mp3`（键 = 音色|语速|音调|文本，QSaveFile 原子写，命中零网络）；`Config` 新增旧键 `voice_chime_voice`/`voice_chime_rate`/`voice_chime_pitch`（默认晓晓/0/0，越界夹取）+ 设置页「语音（TTS）」区兜底音色下拉与语速/音调。③ **接线**：`AppController` 注入 `VoiceChannel::setFallbackSynth()`——仅 DSH 未启用或 `Failed` 触发，`Refused`（403）/`NothingToSpeak`（422）不触发；`finished` 异步回传避免重入；设置保存实时更新选项；退出取消在飞合成；日志记录「语音来源：本地 edge 兜底 · 音色 · 新合成/缓存命中 · 尝试次数」。④ **验证**：`pet_cpp_tests` 35 passed / 1 skipped；`pet_cpp_voice_tests` 8 passed / 1 skipped；`pet_cpp_m3b_tests` 12 passed / 1 skipped；新 `pet_cpp_m3b2_tests` 11 passed / 1 skipped（`PET_CPP_EDGE_LIVE=1` 真实 edge 12 passed / 0 skipped：日志「真实 edge TTS：音色=zh-CN-XiaoxiaoNeural 时长=2304ms 采样率=24000 尝试=1」）；`--self-test` **80 PASS**（源码离屏 + `build/deploy-m3b2` 真实平台，部署 158 MB / 0.8.0，新增 `Qt6WebSockets.dll`）；ruff 净；Python 全量并行 372 文件 / 7502 用例 **7487 passed / 0 failed / 15 skipped / 0 errors**（174.6 s）。⑤ **版本/文档**：桌宠 `4.4.91`→`4.4.92`（C++ 工程 `0.7.0`→`0.8.0`；未打包、未发 Release）；新增 `docs/PR-REPORT-CPP-REWRITE-M3B-2-4.4.92-2026-12-23.md`（登记 INDEX）、台账 R32 追加、`cpp/README.md` 路线图 M3b-2 ✅ / M3b 完成。
> **v4.4.91（2026-12-23，R32 追加）：C++（Qt 6.12）重构 M3b-1——全局热键、语音输入与手动朗读**——用户口径：「继续」（M3a 收尾后按路线图进入 M3b；M3b 拆 M3b-1 全局热键/语音输入/手动朗读与音量 + M3b-2 本地 edge TTS 兜底；只重构桌宠，旧 Python 版与插件未动）。① **全局快捷键**：`core/HotkeySpec` 文本口径（`Ctrl+Alt+P`、裸键仅 F1..F24、非 ASCII 拒绝）+ `platform/RawInputHotkeys`（隐藏窗类 `lpfnWndProc` 注册后不变、按 `hwnd` 全局表派发；`RIDEV_INPUTSINK` Raw Input 主通道，失败自动回退 `RegisterHotKey` + `WH_KEYBOARD_LL`；250ms 去重/自动重复过滤；重装 100 次无崩溃；动作：看看屏幕/截图提问/语音录音·发送·截图并发送，前两个显式提示待 M3c）。② **语音输入**：`core/VoiceInput`（16k 单声道 s16 WAV 封装、≥100ms 且峰值 ≥200 静音判定、idle/recording/pending/sending 状态机）+ `platform/AudioIn`（winmm `waveIn` 4×100ms 缓冲 + 30ms 轮询，设备失败显式）+ `DshClient::transcribe`（`POST /pet/v1/stt` `{audio: base64 WAV, entry, session_id?}` → `transcribed` / 插件错误体透出）；录音键双击确认（600ms 防误触）/录音中再按取消/60s 上限丢弃；发送键结束录音→转写→发对话窗（失败保留 pending 可重试）；截图并发送发送那刻截全屏 PNG 随消息（无录音只发截图）；录音/识别期间气泡 `holdAutoHide` 常驻；语音触发的回复完成时强制朗读。③ **手动朗读/音量**：对话窗新增「朗读」「停止朗读」按钮（`lastAssistantText` 追踪、`ReplySpeechReader::speakNow` 无视自动开关）；`chat_reply_voice_volume`（0–100 默认 100）+ `VoiceChannel::setVolume`；设置页新增朗读音量与「全局快捷键」区（`HotkeyEdit` 录制/清除，五个 `hotkey_*` 键与旧 Python 同名、脏值归一）。④ **验证**：`pet_cpp_tests` 35 passed / 1 skipped；`pet_cpp_voice_tests` 8 passed / 1 skipped；新 `pet_cpp_m3b_tests` 12 passed（真实 DSH STT 门控 13 passed：`真实 DSH STT：转写=。`；`AudioIn` 真实设备录音 200ms；Raw Input `[Raw Input]` 生效、旧通道 `[旧通道]` 生效、重装 100 次无崩溃）；`--self-test` **76 PASS**（源码离屏 + `build/deploy-m3b1` 真实平台，部署 158 MB / 0.7.0）；ruff 净；Python 全量并行 372 文件 / 7502 用例 **7487 passed / 0 failed / 15 skipped / 0 errors**（170.9 s）。⑤ **版本/文档**：桌宠 `4.4.90`→`4.4.91`（C++ 工程 `0.6.0`→`0.7.0`；未打包、未发 Release）；新增 `docs/PR-REPORT-CPP-REWRITE-M3B-1-4.4.91-2026-12-23.md`（登记 INDEX）、台账 R32 追加、`cpp/README.md` 路线图拆 M3b-1 ✅ / M3b-2 待做。
> **v4.4.90（2026-12-23，R32 追加）：C++（Qt 6.12）重构 M3a——语音朗读基础（DSH TTS 主链、FFmpeg 解码 PCM、winmm 播放、回复朗读、duck 音效）**——用户口径：「继续」（M2b-2 完成后按 `cpp/README.md` 路线图进入 M3；M3 拆 M3a 语音朗读基础 + M3b 本地 edge 兜底/热键/语音输入 + M3c OCR/报时节日一签主动唤醒；只重构桌宠，旧 Python 版与插件未动）。
① **文本清洗与切句** `core/SpeechText.*`：移植旧 Python `chat_reply_voice.py` 口径（`stripActions` 全/半角括号舞台指示、嵌套逐层剥、不配对保留、行内代码括号不算、英文补空格；`cleanForSpeech` 代码块→代码略/去图/链接留字/去标题引用列表表格与强调/去标签；`splitSentences` 按句末标点切句、80 字软切或硬切、纯标点丢弃）。
② **DSH TTS 客户端** `core/DshTts.*`：`POST /pet/v1/tts` + `x-pet-strips-actions: 1` + `authorization`；响应 `{url,key,ring,ringName,cached,ms}` → `GET` 音频 → `tts-cache/dsh-<key>.mp3`（QSaveFile 原子写，同键复用不重下）；音频魔数准入；结论三分：403 `tts-disabled`→Refused、422 `tts-nothing-to-speak`→NothingToSpeak、其余→Failed（`fallbackCategory` 归类）。
③ **解码与播放** `core/AudioClip.*`（FFmpeg libavformat/libavcodec/libswresample → S16 交错 PCM，时长上限 180s）；`platform/AudioOut.*`（winmm `waveOut` 独立设备 + 25ms 轮询 `WHDR_DONE` + 样本缩放音量；不引 QtMultimedia）。
④ **语音通道** `core/VoiceChannel.*`：`Idle→Synthesizing→Playing` 单通道一次一句；忙时 `speak()` false；45s/时长+8s 看门狗；`stop()` 取消不发 finished；`setFallbackSynth()` 兜底钩子（M3b edge 接入点）；`speechStarted/Finished/Failed/Refused/Skipped/speakingChanged`。
⑤ **回复朗读** `core/ReplySpeechReader.*`：`feed(text, sessionId, entry)` 拆句替换未播同源队列、通道空闲每 250ms 滴灌一句；开关 `chat_reply_voice_enabled`（默认关，设置页「语音（TTS）」区）；`AppController` 累积 token，`completed` 喂入；失败/拒绝在对话窗 `appendNotice`；语音期间点击音效降到 30%（`PetWindow::setAudioDuck`）。
⑥ **验证**：`pet_cpp_tests` **35 passed / 1 skipped**（6503 ms）；新 `pet_cpp_voice_tests` **8 passed / 1 skipped**（1894 ms，6 用例 + init/cleanup）；真实 DSH TTS 门控用例 3 passed（`PET_CPP_DSH_URL=http://192.168.1.170:3001`，环 breeze / 2208 ms / 24000 Hz 单声道 / 插件缓存命中）；`--self-test` **72 PASS / exit 0**（源码离屏 + 部署真实平台各一次）；部署 `build/deploy` 158 MB（0.6.0）；真实桌面冒烟 17 s 工作集 58.4 MB / 私有 33.9 MB / 线程 10；ruff 净；Python 全量并行 372 文件 / 7500 用例 **7485 passed / 0 failed / 15 skipped / 0 errors**（171.5 s）。
⑦ **版本/文档**：桌宠 `4.4.89`→`4.4.90`（C++ 工程 `0.5.0`→`0.6.0`；未打包、未发 Release）；新增 `docs/PR-REPORT-CPP-REWRITE-M3A-4.4.90-2026-12-23.md`（登记 INDEX）、台账 R32 追加（32 轮 / 253 段）、`cpp/README.md` 现状/目录/路线图（拆 M3a ✅ / M3b / M3c）/限制重写。⑧ **收尾**：`petWindowAutoTurnAndMove` 偶发 `dx != 0` 改为等水平位移再断言（连跑 6 次通过）；`pet_cpp_voice_tests` 真实 DSH 门控用例增加 `PET_CPP_DSH_PLAY=1` 真实设备播放探针（实测 `真实设备播放完成：2208ms`，9 passed）；PR 报告补齐三必备章节（`修改文件说明` / `实机运行记录`）。
> **v4.4.89（2026-12-23，R32 追加）：C++（Qt 6.12）重构 M2b-2——图片附件、文件解读、会话缺失自愈与真实 DSH 联调**——用户口径：「我已经连上dsh了，继续吧」（M2b 收口 + 真机联调；旧 Python 版与插件未动）。
① **真实 DSH 联调**：启动真实插件（DSH 0.3.0 + pet-suite 0.1.0，监听 `192.168.1.170:3001`，`127.0.0.1` 不可达）用环境变量门控用例 `dshRealServerProbe` 验证：health 0.1.0、pet-ai 会话解析（`桌面·对话`，档 桌宠c，角色 小鲸鱼群聊版 proplus+）、历史 5 行、真实发送「…回一句收到就行」→ 模型回复「收到。」（9.6 s）；同步修复真实插件 `POST /sessions` 的 `slot` 为 id 字符串导致档名为空（改 `GET /sessions` 总览补查，按入口缓存标题/档/角色并在缓存命中发送时重发元数据）。
② **图片附件**：对话窗拖入图片 /「图片…」按钮 / Ctrl+V 粘贴剪贴板图片（png/jpg/jpeg/webp/gif，≤5 张、单张 ≤10 MB）→ 待发送标签 → 发送时逐张 `POST /pet/v1/sessions/{id}/attachments` 上传，引用随 `messages.attachments` 发出；纯图消息文本兜底「请看看这张图片。」。
③ **文件解读**：拖文本文件到对话窗或桌宠主窗（或「图片…」选文本）→ `core/FileInterpret` 有界读取（每文件 ≤remaining*4+4 字节）+ 拼装清单/代码块/指令 → 固定发 `pet-files` 入口（D126）；预算 18,000 字（插件 `MAX_TEXT` 20,000 余量；旧 Python 200k 会被拒收）；超预算/读不出显式提示；`file_interpret.enabled` 设置开关。
④ **会话缺失自愈**：发消息/拉历史遇 404 或「会话不在 pet 映射中」→ `POST /pet/v1/admin/bindings {op:forget-session}` 两段式（自动取 confirmCode 带码重发）→ 清入口缓存 → 重新解析 → 重试一次；失败才显式报错。
⑤ **配置/构建**：`fileInterpretEnabled`（默认 true，嵌套 `file_interpret`）；CMake 工程 `0.4.0`→`0.5.0`，新增 `FileInterpret.*`。
⑥ **验证**：Qt Test **35 passed / 0 failed / 1 skipped**（6478 ms，含 init/cleanup 36 项；新增 4 用例：图片上传与引用、6 请求序列的缺失自愈重试、文件解读拼装/预算/空文件、`file_interpret` 配置；门控真实联调 3 passed / 0 failed，含发送 9628 ms）；`--self-test` **64 PASS / exit 0**（源码离屏 + 部署真实平台）；部署 `build/deploy` **158 MB**（`whale-pet-cpp 0.5.0` 启动日志确认）；内存采样工作集 57.5→57.8 MB / 私有 33.6 MB / 线程 10；ruff 净；Python 全量并行 372 文件 / 7496 用例 **7481 passed / 0 failed / 15 skipped / 0 errors**（174.5 s）。
⑦ **已知限制**：文件解读仅文本后缀（PDF/Word 等二进制不支持）；对话窗只拉最近 50 条；口令明文存 `cpp-config.json`；DSH 只监听局域网地址时需在设置里填局域网地址（默认仍 `127.0.0.1:3001` 与旧版一致）。版本 `4.4.88`→`4.4.89`（Python 行为未改；未打包、未发 Release）。详见 [docs/PR-REPORT-CPP-REWRITE-M2B-2-4.4.89-2026-12-23.md](docs/PR-REPORT-CPP-REWRITE-M2B-2-4.4.89-2026-12-23.md)。
> **v4.4.88（2026-12-23，R32 追加）：C++（Qt 6.12）重构 M2b-1——DSH 连接与 HTTP/SSE 桥接、对话窗、设置页 DSH 连接**——用户口径：「继续」（M2 拆 M2a 行为/设置 + M2b-1 DSH 连接/桥接/对话窗 + M2b-2 文件解读/图片附件/自愈；只重构桌宠，旧 Python 版与插件未动）。
① **DSH 连接配置**：`chat.enabled` 总开关 + 嵌套 `chat.dsh`（`enabled`/`base_url` 默认 `http://127.0.0.1:3001`、旧默认 `:3080` 自动迁移/`token`/`entry` 默认 `pet-ai`，与旧 Python `config.json` 同形；口令与入口归一化、脏值容错）；未启用时对话入口显式提示「还没连接 DSH…」、无本地模型回退。
② **协议层** `core/DshProtocol.*`：SSE 增量帧解析（跨切片缓冲、CRLF 容忍、注释丢弃）、事件映射（token 正文增量 / tool 活动行含参数预览截 120 字 / done 回合结束 / error 显式失败）、历史投影（跳过 tool/空行、附件 `[图片 名]` 占位）、地址与入口归一化、HTTP 错误优先取插件 `{ok:false,error:{code,message}}` 中文 message。
③ **客户端** `core/DshClient.*`（Qt Network 异步）：`POST /pet/v1/sessions` 解析并缓存入口会话（sessionId / 标题 / 档名 / 角色卡名）；改地址或口令清缓存；`POST /pet/v1/sessions/{id}/messages` 发最新一条用户文本 + `client_msg_id` 幂等键并消费 SSE；`GET .../messages` 拉历史；`cancelStream()` 主动停止（`finished("cancelled")`，不算故障）；重复发送 JSON `{duplicate:true}` → `finished("duplicate")`；HTTP 错误 / error 帧 / 无 done 断流 / 连接失败全部显式中文报错。
④ **对话窗** `ui/ChatWindow.*`：托盘与主窗右键「打开对话…」；标题栏连接状态 +「档 · 角色 · 会话标题」，转写区呈现历史/用户/流式回复/工具活动/错误；输入框 Enter 发送、忙时禁用并显示「停止」；打开即拉历史（正在回复时不覆盖）。
⑤ **设置页**新增「DSH 连接（对话 / AI 能力）」区：启用开关、地址、口令（密码框）、对话入口（未启用时禁用输入），保存归一化并实时更新客户端连接（停用/换连接时取消旧流）。
⑥ **配置/构建**：`Config` 新增 `chatEnabled`/`dshEnabled`/`dshBaseUrl`/`dshToken`/`dshEntry`，JSON 以嵌套 `chat`/`chat.dsh` 落盘；CMake 工程 `0.3.0`→`0.4.0`、链接 `Qt6::Network`。
⑦ **验证**：Qt Test **31 passed / 0 failed**（7991 ms，含 init/cleanup；新增 6 个用例：协议 SSE/事件/历史/错误提取、配置嵌套与迁移/脏值、假服务器端到端解析会话→SSE 2 token+工具活动+done→历史、错误路径（未启用/error 帧/401/断流/duplicate）、对话窗流式展示与忙时停止、设置页 DSH 字段）；`--self-test` **60 PASS / exit 0**（源码离屏 + 部署目录真实平台各一次）；部署 `build/deploy` **158 MB**（含 `Qt6Network.dll`；旧 M1 与 `deploy-m2a` 清理）；真实桌面冒烟启动日志正常（`0.4.0`、托盘可用、DSH 对话窗就绪，DSH 未启用）；本机 3001 未运行 DSH 插件故真机联调未做（假服务器已覆盖协议）；ruff 净；Python 全量并行 372 文件 / 7494 用例 **7479 passed / 0 failed / 15 skipped / 0 errors**（189.5 s）。
⑧ **已知限制**：文件解读/图片附件/会话缺失自愈未接（M2b-2）；对话窗只发纯文本、只拉最近 50 条；口令明文存 `cpp-config.json`（未接系统钥匙串）；热键未接（随 M3）；与真实插件真机联调待验。版本 `4.4.87`→`4.4.88`（Python 行为未改；未打包、未发 Release）。详见 [docs/PR-REPORT-CPP-REWRITE-M2B-4.4.88-2026-12-23.md](docs/PR-REPORT-CPP-REWRITE-M2B-4.4.88-2026-12-23.md)。
> **v4.4.87（2026-12-23，R32 追加）：C++（Qt 6.12）重构 M2a——待机动作池与自动走动、拖拽惯性物理、自动自言自语、设置页、点击音效音量**——用户口径：「继续」（M1 验收后按 `cpp/README.md` 进入 M2；原 M2 拆 M2a 行为/设置 + M2b 聊天·DSH，热键随 M3 动作接入，旧 Python 版与插件未动）。① **待机动作池**：每播完一圈待机动画掷骰（30% 待机 / 10% 转向 / 40% 随机动作 / 20% 自动走动）；转向播完翻转朝向（`facing` 落盘、`right` 水平镜像绘制与命中）；中线滞回带（7%）纠正朝向，朝向只跟随移动与转向；走动按屏幕可用区 + `body_box` 可达界选方向、位移 [60,240]px、`move_strides.json` 步幅整圈量化 + 圈内逐帧位移曲线驱动窗口位置（速度=步态速度），到位落盘；`no_move` 跳过移动。② **拖拽物理**（`drag_physics`）：过阻尼弹簧跟随鼠标 + 0.15s 轨迹估算松手初速（末端均速/峰值加权/加速增益/软上限，`throw_strength` 四档 3600–9000px/s），超 500px/s 进入抛掷（重力 1400、反弹 0.68、摩擦 2.5/s、低速截止），落地保存位置回待机。③ **自动自言自语**：`self_talk_enabled` 按 [min,max] 秒随机排程（5–3600，max≥min），到点（可见且非点击/拖拽/抛掷/门禁）弹随机台词气泡，下次间隔加气泡时长。④ **设置页**：托盘/右键「设置…」，角色/点击音效开关+音量/点击自言自语/自动自言自语（间隔、时长、台词编辑：去重、截 120 字、留空默认五句）/拖拽物理/甩出力度/禁止自动走动；保存原子写盘、主窗实时生效、位置朝向不被旧快照覆盖，保存失败弹窗。⑤ **点击音效音量生效**：`SoundPlayer` 改 winmm `waveOut` 直放 16-bit PCM WAV 并按样本缩放 `click_sound_volume`（0–100），未引 QtMultimedia。⑥ **配置**：新增 `drag_physics`、`throw_strength`、`no_move`、`self_talk_min_interval`、`self_talk_max_interval`、`facing`（键名兼容旧 `config.json`，脏值容错/夹取）。⑦ **验证**：Qt Test **25 passed / 0 failed**（5768 ms，新增 8 条含真实鼠标快甩入 Thrown 并落地、慢拖原地放下、设置页 accept）；`--self-test` **51 PASS / exit 0**（源码离屏与部署目录真实平台各一次）；真实桌面运行：10 s 自动命中 `漂浮踏步` 走 2 圈 130px 并到位落盘，工作集 55.6–55.8 MB / 私有 33.0–33.1 MB / 线程 10，部署 `build/deploy-m2a` **158 MB**（`build/deploy` 被用户运行中的 M1 实例占用，exe 被锁未覆盖，见报告 §四）；Python 全量并行 372 文件 / 7494 用例 **7479 passed / 0 failed / 15 skipped / 0 errors**（复跑 ~176s），ruff 净。⑧ **已知限制**：热键/档·会话/聊天·DSH 桥接未接（M2b/M3）；抛掷按整窗边界；走动无帧间补点外推；音效仅 16-bit PCM WAV（duck/mp3 未接）；设置页为原生控件朴素表单。版本 `4.4.86`→`4.4.87`（Python 行为未改；C++ 工程 0.3.0；未打包、未发 Release）。详见 [docs/PR-REPORT-CPP-REWRITE-M2A-4.4.87-2026-12-23.md](docs/PR-REPORT-CPP-REWRITE-M2A-4.4.87-2026-12-23.md)。
>
> **v4.4.86（2026-12-23，R32 追加）：C++（Qt 6.12 LTS）重构 M1——webm 透明动画、点击回应与门禁、气泡、点击音效**——用户口径：「继续吧」（M0 底座验收后进入 M1）。① **动画解码选型（实测拍板）**：角色 webm 是 VP9 + WebM alpha；Qt 6.12.1 的 `QMediaPlayer`/`QVideoSink` 实测丢 alpha（角落像素 `ARGB(1,0,0,0)`、输出 rgb24 黑底），且 Qt 自带精简 `avcodec-63.dll` 不含 libvpx → 改用 **FFmpeg 8.1 LGPL shared（`libvpx-vp9`）直接走 libavformat/libavcodec/libswscale**，转 RGBA8888 保留透明；后台 `std::thread` 解码 + 6 帧有界队列 + GUI 按素材 fps 取帧（`ClipPlayer`，循环用 seek+flush，一次性播完发 `clipFinished`）。② **交互（对齐 Python 版口径）**：主窗 640×360×0.72=461×259 绘制动画；左键只在 alpha≥16 的像素命中；拖动 ≥5px 播 `drag/` 悬空循环、松开回待机并落盘位置；未拖动松开随机播一条 `click/`（尽量不重复上一条）+ `assets/sounds/click.wav`（winmm `PlaySoundW` 异步）；`click_show_self_talk` 开时弹 `SpeechBubble` 头顶气泡（默认五句台词/3.2s，带 `holdAutoHide()/releaseAutoHide()` 暂停恢复，4.4.83 机制提前备好给 M3 语音）；**点击互动门禁**：动画未播完或气泡还在屏上时再次点击忽略。③ **配置**：新增 `click_show_self_talk`、`self_talk_enabled`、`self_talk_texts`、`self_talk_duration_seconds`（键名兼容旧 `config.json`）。④ **测试/验证**：Qt Test 17 passed / 0 failed（855 ms，含 webm alpha/rewind、播放器循环/一次性、气泡暂停/幂等/恢复、点击门禁、真实鼠标点击与抓图透明性）；`--self-test` 33 PASS / exit 0；真实桌面运行 5 s 无错误（工作集 55.3 MB）；部署目录 157 MB（Qt ~30 MB + FFmpeg 5 DLL ~126 MB）自检 33 PASS。⑤ **未做/限制**：音量未生效（`PlaySoundW` 无单次音量，M3 音频引擎接管）、拖拽无物理惯性、move/turn/random 与自动自言自语节奏未接、frameseq 未用（直接解 webm 够用）、FFmpeg 包体待 M4 精简。版本 `4.4.85`→`4.4.86`（Python 行为未改；未打包、未发 Release）。详见 [docs/PR-REPORT-CPP-REWRITE-M1-4.4.86-2026-12-23.md](docs/PR-REPORT-CPP-REWRITE-M1-4.4.86-2026-12-23.md)。
>
> **v4.4.85（2026-12-23，R32 追加）：C++（Qt 6.12 LTS）重构底座 M0 落地——新建 `cpp/` 独立工程，旧 Python 版原样保留**——用户口径：「保留现在的，新建一个文件夹在里面进行c++的重构。我测完没问题再完全清除旧的，用C++版的」「只重构桌宠」。① **工程**：`cpp/`（CMake 4.3.1 + VS 2026 18.13 / MSVC 14.52 + Qt 6.12.1 msvc2022_64）产出静态库 `pet_cpp_core`、GUI 可执行 `whale-pet-cpp.exe`、Qt Test `pet_cpp_tests.exe`；数据目录独立 `%APPDATA%/dsh-pet-cpp`（配置 `cpp-config.json`/日志 `pet-cpp-<pid>.log`/锁 `instance.lock`，与 Python 版 `dsh-pet-standalone` 并存互不干扰），素材只读复用仓根 `assets/`。② **M0 能力**：透明置顶无边框 Tool 主窗（不抢焦点、图标占位、左键拖动、右键菜单、位置记忆/默认右下角）、系统托盘（显示隐藏/回到右下角/退出，无托盘降级）、单实例、容错 JSON 配置（损坏回退默认、越界夹取）、Qt 消息处理器落盘日志、`--self-test` 14 项自检、Qt Test 6 用例、`windeployqt` 部署冒烟（32 MB 独立目录自检通过）。③ **约定**：只重构桌宠、旧 `pet/`/`tests/`/打包脚本与插件一律未动；已定 TTS 口径 **保留桌宠本地 edge 兜底**（桌宠不假设 DSH 在线，C++ 需 QtWebSockets 客户端；Qt 6.12 已含 qtmultimedia/qtwebsockets 安装）。路线图 M0–M4 见 [cpp/README.md](cpp/README.md)。④ **验证**：本机 `pet_cpp_tests.exe` 8 项（含 init/cleanup）全过、`--self-test` 退出 0（17 行全 PASS）、离屏正常启动日志正常、部署目录自检 0；Python 全量并行 372 文件 / 7490 用例 **7475 passed / 0 failed / 15 skipped / 0 errors**（176.2 s，含新报告登记）。版本 `4.4.84`→`4.4.85`（Python 行为未改；未打包、未发 Release）。详见 [docs/PR-REPORT-CPP-REWRITE-M0-4.4.85-2026-12-23.md](docs/PR-REPORT-CPP-REWRITE-M0-4.4.85-2026-12-23.md)。
>
> **v4.4.84（2026-12-22，R32 追加）：Raw Input 隐藏窗口的 WndProc 被释放后仍被窗口类引用，重装热键后原生闪退**——用户口径：「刚刚桌宠闪退了，什么原因」。① **现象/根因**：同一晚两次闪退（23:28 pid 25372 进程 4.4.82、23:48 pid 16012 进程 4.4.83），WER 均报 `python.exe` 出错模块 `unknown`、`0xc0000005` / `0xc000001d`（偏移低 12 位均 `0xfc1`），faulthandler 栈顶在 `app.exec()`；4.4.81 的 `_create_raw_input_window` 注册窗口类 `DshPetRawInputSink` 只做一次，`lpfnWndProc` 永久绑定首个 ctypes 回调，但回调对象只存在 `_RAW_WINDOW_HANDLERS[hwnd]`，销毁窗口即释放——每次保存设置/配置 watcher 触发 `apply()`（clear+重建）从第二次起窗口类就是悬空 thunk（实测 thunk 地址低 12 位 `0xfc0`）。② **修法**：`platform_win._raw_window_wndproc()` 返回进程级唯一、模块全局强引用保活的 WndProc（`_RAW_WINDOW_WNDPROC` 永不释放）；类注册只写它，`_RAW_WINDOW_HANDLERS[hwnd]` 改存 handler、按 hwnd 分派 `WM_INPUT`；销毁只摘 handler。③ **测试**：新增 `tests/test_raw_input_window.py` 3 条（类回调地址 == 稳定回调且跨销毁/GC/重建同一对象；旧窗销毁后 WM_INPUT 只到新 handler；handler 异常不外泄）；定向 85 passed、全量并行 372 文件 / 7486 用例 **7471 passed / 0 failed / 15 skipped / 0 errors**（172.0 s）。版本 `4.4.83`→`4.4.84`（未打包、未发 Release）。详见 [docs/PR-REPORT-RAWINPUT-WNDPROC-UAF-4.4.84-2026-12-22.md](docs/PR-REPORT-RAWINPUT-WNDPROC-UAF-4.4.84-2026-12-22.md)。
>
> **v4.4.83（2026-12-22，R32 追加）：语音生成/朗读期间气泡不再先消失——暂停自动隐藏 + 尾句按朗读口径匹配**——用户口径：「桌宠生成语音到读完期间不可互动遵守了，但气泡却先消失了。看下有没有其他地方有类似问题」。① **根因**：点击门禁等的是语音状态（音频通道不空闲），气泡却按固定/估算时长自动隐藏；TTS 冷合成/慢速朗读超过估算就先收气泡。② **同类共修 4 处**：`show_speech_bound_bubble`（AI 回复 / 文件解读 / 直播回复 / 主动唤醒消息，原 4s+300ms/字估算）；点击自言自语（原默认 3.2s）；语音输入回答气泡（`speak()` 被通道接受后暂停、播完或未接受/异常时释放）；`speech_bound_finished` / `speech_bound_abort` 尾句匹配改按 `clean_for_speech` + `split_sentences` 口径（回复原文带 `（尾巴僵直）` 之类舞台动作也能对上，不再挂到兜底时长）。③ **机制**：`PetSpeechBubble.hold_auto_hide()` / `release_auto_hide()` 停/续 `_hide_timer` 并保留剩余毫秒（剩余≤0 恢复即收）；`begin_click_interaction(speech_pending=True)` 暂停气泡倒计时，`_poll_click_interaction` 只对非文字绑定（点击自言自语）在语音空闲后恢复剩余，文字绑定等尾句/解绑出口（避免句间通道短暂空档误恢复）；解绑/覆盖/隐藏清暂停态。④ **核对不改**：报时 / 节日 / 每日一签 / 主动识屏等独立播报气泡不参与点击互动门禁，各自时长不动。⑤ **测试**：新增 11 条（定时器暂停/恢复/幂等/归零即收、真实 `PetSpeechBubble` 绑定期间不隐藏、尾句动作匹配/abort、点击自言自语语音结束恢复、语音输入 `speak` 成功/未接受/异常、气泡未上屏不误暂停）；受影响切片 202 passed。版本 `4.4.82`→`4.4.83`（未打包、未发 Release；当前仓库无软件 Release）。详见 [docs/PR-REPORT-SPEECH-BUBBLE-HOLD-4.4.83-2026-12-22.md](docs/PR-REPORT-SPEECH-BUBBLE-HOLD-4.4.83-2026-12-22.md)。
>
> **v4.4.82（2026-12-22，R32 追加）：许可证与主仓统一为 AGPL-3.0-or-later（保留上游 MIT 声明）**——用户口径：「桌宠咱们可以改成和主仓一样吗」。① **变更**：自本版起项目衍生部分按 **AGPL-3.0-or-later** 发布（仓根 `LICENSE` 换为 AGPL-3.0 全文，新增 `NOTICE`：版权 + AGPL §7(b) 保留署名 `PangBai-x/dsh-pet-indesktop` 要求 + 上游 MIT 声明全文 + 旧版本说明）；`UPSTREAM.md`、`README.md`、`THIRD_PARTY_NOTICES.md` 同步（新增第 0 节保留上游 MerZlin 的 MIT 版权与许可原文；第 3 节 lunar-python 措辞随许可更新）；三端构建与 Android APK 资产随包携带 `LICENSE` / `NOTICE` / `THIRD_PARTY_NOTICES.md`。② **合规要点**：上游 MerZlin/dsh-pet-indesktop（MIT）的版权与许可声明原样保留（MIT 许可允许再许可，但不允许删除原声明）。同日用户补充确认「之前的桌宠没人下载过，都是咱们自己测试下载的，把之前的也改成新协议，或者删掉」→ 已删除旧 Releases（v4.4.61 / v4.4.65 / v4.4.72 / v4.4.77）及对应 tag，本仓历史重置为单条 AGPL 初始提交（与主仓同口径；本机保留 `backup/pre-agpl-history` 备份分支、不推送）；旧 tag / 历史快照不再提供 MIT 副本，`NOTICE` 中旧的「旧版本仍为 MIT」说明改为「旧 Release 已撤回、当前仓库与 v4.4.82 起发布物均按 AGPL」；指向旧 Release 的静态兜底清单 `update.json` 一并移除（新 Release 发布后再恢复）。③ **不在 AGPL 范围内的素材**：角色动画素材（CC BY-NC-SA 类，仅限个人非商业）、可下载的 xiaoke 素材包（CC BY-NC-SA 4.0）——代码可商用但素材不可商用，与主仓 xiaoke 素材的情况一致。版本 `4.4.81`→`4.4.82`（未打包、未发 Release；当前仓库无软件 Release）。详见 [docs/PR-REPORT-LICENSE-AGPL-4.4.82-2026-12-22.md](docs/PR-REPORT-LICENSE-AGPL-4.4.82-2026-12-22.md)、[docs/PR-REPORT-WITHDRAW-OLD-RELEASES-4.4.82-2026-12-22.md](docs/PR-REPORT-WITHDRAW-OLD-RELEASES-4.4.82-2026-12-22.md)。
>
> **v4.4.81（2026-12-22，R32 追加）：全局热键改用 Raw Input 主通道——LOL 等管理员权限游戏里也能触发**——用户口径：「像lol这种游戏，无法触发热键」。① **根因**：LOL 以管理员权限运行，普通权限桌宠的 `RegisterHotKey`（WM_HOTKEY）、4.4.66 加的低级键盘钩子（WH_KEYBOARD_LL）和 `GetAsyncKeyState` 都会被 UIPI 拦掉，所以钩子回退在 LOL 实测仍无效。② **修法**：优先用 Raw Input（`RIDEV_INPUTSINK`，走设备栈、不经钩子链与窗口消息权限判定），注册到一个专属的隐藏原生窗口（`platform_win._create_raw_input_window`，Qt 原生事件过滤器实测收不到隐藏 Qt 窗的 `WM_INPUT`）；用原始输入事件自行维护按下键集合与修饰键状态（左右 Ctrl/Alt/Shift/Win 都认），命中绑定 → `QTimer.singleShot` 回事件循环派发。**Raw Input 生效时不再注册 `RegisterHotKey`**（实测：注册成系统热键后主键按下会被系统吞掉，原始输入只收到抬起）；Raw Input 装不上时才退回旧通道（RegisterHotKey + 低级钩子）。Raw Input 只监听不吞键，同键被其他软件占用时两边都会响应。③ **验证**：注入 Ctrl+Alt+K 实测经真实 Raw Input 窗口触发；其余键/缺修饰键/多修饰键/自动重复/松开重按均正确；`tests/test_hotkeys.py` 82 passed；全量并行 371 文件 / 7467 用例。版本 `4.4.80`→`4.4.81`（未打包、未发 Release）。详见 [docs/PR-REPORT-HOTKEY-RAWINPUT-4.4.81-2026-12-22.md](docs/PR-REPORT-HOTKEY-RAWINPUT-4.4.81-2026-12-22.md)。
>
> **v4.4.80（2026-12-22，R32 追加）：Windows 包体回落——只打内置角色（不再整树拷贝 `assets/characters`）**——用户口径：「为什么从4.4.72开始，包体大了这么多。清理了这么多东西反而变大了。出了什么问题，macos多个版本几乎无变化，linux反而变小了」。① **根因**：4.4.72 起 Windows 包比 4.4.65 多出约 123 MB（portable 349.7→475.6 MB、setup 299.6→424.1 MB），不是依赖或代码，而是打包机素材目录里的 `assets/characters/xiaoke` 工作树（自带 `.gitignore: *`、未入库，`git ls-files` 为空）被 `--add-data assets/characters` 整树拷进包（去 events/random 后 123,211,851 B：videos 40.7 MB + frameseq 75.1 MB + artwork 1.7 MB）；Linux/macOS 由 CI 干净检出构建，没有该目录，所以几乎无变化。② **修法**：新增 `scripts/bundle_assets_manifest.py`，以 `pet.catalog.CHARACTERS` 为唯一来源输出内置角色 add-data 条目；`build_onedir.ps1` / `build_linux.sh` / `build_macos.sh` 逐条传入，不再整树拷贝（`xiaoke` 只走可下载素材包）。③ **实测**：本机重打 webm-chat → 产物只剩 `dafeiyu`，onedir 592,830,260 B、portable zip 349,717,471 B（回到 4.4.65 同量级），主/设置窗冒烟、TTS/OCR/编码/DLL 链全部通过。新增 `tests/test_packaging_builtin_characters.py`。版本 `4.4.79`→`4.4.80`（未打包、未发 Release）。详见 [docs/PR-REPORT-BUNDLE-EXTRA-CHARACTER-4.4.80-2026-12-22.md](docs/PR-REPORT-BUNDLE-EXTRA-CHARACTER-4.4.80-2026-12-22.md)。
> **v4.4.79（2026-12-22，R32 追加）：默认角色 id `shenshen` → `dafeiyu`，内置素材口径 `dafeiyu-1.0.0`**——用户口径：「把 id：shenshen 改成 dafeiyu，初始的素材改成 dafeiyu-1.0.0 就对了」。① **默认角色与内置素材改名**：`pet/catalog.py` `DEFAULT_CHARACTER` / `CHARACTERS` 改 `dafeiyu`，新增 `BUILTIN_CHARACTER_VERSION = '1.0.0'`、`LEGACY_CHARACTER_IDS = {'shenshen': 'dafeiyu'}`、`canonical_character_id()` / `character_dir_names()`；内置素材 `assets/characters/shenshen` → `assets/characters/dafeiyu`（106 段 + manifest id/name=dafeiyu、version=1.0.0）；CI 三端、`scripts/*`、`packs-index.json`（id/name）同步。② **读入归一与兼容**：`pet/config.py` 的 `character` / `character_aliases` / `character_profiles`、`pet_profiles.py` / `settings_slot_config.py` / `quick_chat.py` 读入即按别名归一；`pack_download.py` 对旧包注册表与已发布 `dafeiyu-2.0.0-640x360.zip` 里的旧 id `shenshen` 归一（包不重打、sha256 不变）；`catalog.py` 查素材目录/活动包按 `character_dir_names` 兼容旧 `shenshen` 目录。③ **一次性数据迁移** `pet/character_migration.py`（主进程与独立设置进程启动时各跑一次，幂等）：`characters/shenshen/` → `characters/dafeiyu/`（冲突保留新内容、旧条目不动并记警告）、已装包 `character.json` / `manifest.json` 的旧 id 归一、`sessions*/shenshen/*.json` → `sessions*/dafeiyu/` 并改文件内 `character_id`（跳过 `memory.json`）。④ 已有 2.0.0 素材包者无需重下载（本机即此情况）；版本 `4.4.78`→`4.4.79`（未打包、未发 Release）。详见 [docs/PR-REPORT-CHARACTER-ID-DAFEIYU-4.4.79-2026-12-22.md](docs/PR-REPORT-CHARACTER-ID-DAFEIYU-4.4.79-2026-12-22.md)。
> **v4.4.78（2026-12-22，R32 追加）：DSH 连不上时 AI 对话不再残留缓存对话 + 切换对话后台拉历史不卡 GUI**——用户口径：「dsh在连不上时，AI对话里的对话还在，没有消失，在切换不同对话的时候会卡住不动甚至卡死」。① **连不上 = 对话消失**：`pet/chat/widgets.py` 的 `_refresh_sessions` 降级分支与 `_load` 降级分支（DSH 启用且投影未成功）一律清空侧栏、标题「暂无会话」、消息区只显示「正在连接 DSH…」/「DSH 未连接，暂时没有对话 + 原因」——不再列同地址缓存对话、不再渲染缓存消息（此前 `_load` 只在 `session.messages` 为空时空态，缓存有消息时会把刚清掉的界面又画回来）；磁盘缓存文件保留不删，重连后由投影恢复。② **切会话不再卡死**：根因是 `select_session` 在 GUI 线程同步 `_apply_dsh_history` → `provider.fetch_history` 真实 HTTP（超时 30s，Windows 回环拒绝约 2s），DSH 连不上/慢时整窗冻结；改为 `pet/chat/dsh_sync.py` 新增 `prefetch_history()` + `_schedule_history_fetch` 后台线程（`chat-dsh-history`）预取，`_dsh_prefetch_done` 新增 `kind == "history"` 回放分支，按 `_session_fetch_token` 丢弃过期结果；离线时 `select_session` 直接返回不联网。测试/替身（无 `uses_network`）仍同步执行。版本 `4.4.77`→`4.4.78`（未打包、未发 Release）。
> **v4.4.77（2026-12-21，R32 追加）：运行时不再留上游仓库链接**——用户口径「直接删除上游连接不是更彻底」。① **右键「GitHub 项目页」改开本仓库**（`context_menus/registry.py` + `shared.py` 转发 `UPDATE_REPO_URL`）；② `pet/updater.py` 删掉 `REPO` / `REPO_URL` 两个常量，可信 github.com 路径白名单只剩本仓库（旧素材包若仍写上游地址会被拒，现有 `packs-index.json` 已是本仓库地址）；③ **静态兜底清单 `update.json` 从上游 v4.4.0（8 个上游下载 URL）换成本仓库已发布的 v4.4.72（4 资产、大小与 SHA-256 取自 Release API）**——GitHub API 限流 / 不通时不会再退回上游；④ 设置页「打开下载页」再过一道归属校验 `release_page_url()`：只有 `https://github.com/PangBai-x/dsh-pet-indesktop/...` 才放行，其余（含旧清单带回的上游 tag）一律回本仓库。**保留**：设置页「原作者 @MerZlin」署名链接（MIT 署名，用户 R30 明确要求保留）。版本 `4.4.76`→`4.4.77`（已打包并发布 [v4.4.77](https://github.com/PangBai-x/dsh-pet-indesktop/releases/tag/v4.4.77)）。
>
> **v4.4.76（2026-12-21，R32 追加）：切换角色卡死（AppHang）修复——GUI 线程 GC + watcher 重入保护 + 旧库收口 + 切换看门狗**——外机 2026-12-18 08:21 切换角色时 Application Hang（1002/1001，无 WER/dump，日志停在 08:20:59 全屏心跳后、后台线程同时失声）。① **跨线程 Qt/GIL 死锁根治（D125 类）**：关闭自动循环 GC，改为 GUI 线程 `QTimer` 每 60s 显式 `gc.collect()`——后台线程不再回收带 Python 覆写的 QObject，消除「worker 持 Qt 锁等 GIL / GUI 线程持 GIL 等 Qt 锁」互等；② **legacy 配置 watcher 重入保护**：`switch_character` 置 `_switching_character`，重建窗口中途（音效预热泵事件等）watcher 不再拿旧窗角色判成外部切换而递归重建/关旧窗，切换结束同步签名；③ **旧素材库收口**：legacy `_build_window` 替换旧窗时对旧 `MovieLibrary` 调 `shutdown()`，不再残留 clip / 预热线程 / 帧序列供给线程；④ **卡死取证**：切换角色期间挂 8s C 层 `faulthandler` 看门狗（不依赖 GIL，到点把全部线程栈写入 `pet-crash-<pid>.log`）；overlay 切换补日志。版本 `4.4.75`→`4.4.76`（未打包、未发 Release）。
>
> **v4.4.75（2026-12-21，R32 追加）：盘上残留的退役键一次清干净**——用户口径「既然要清就清干净，只要是已经确定没用的」。按两条证据认定：① 键名在 `pet/` 源码里**带引号字面零次出现**；② 对应能力确已退役（D51 余额 / 成本 / 子宠播种、D52 灵动岛、D88 全屏免打扰、游戏帧率、harness 启动、网络探测、D86 改名前的插件合成开关）。新增清理 22 个顶层键（`spawn_inherit_size` / `spawn_scale` / `spawn_inherit_dynamic_island`、`quick_launch_apps`、`quiet_also_on_fullscreen`、`balance_refresh_minutes` / `balance_tier_labels_mode` / `balance_tier_label_peak` / `balance_tier_label_idle` / `balance_tier_color_enabled`、`agent_cost_enabled`、`golden_spin_on_click` / `golden_spin_direct`、`harness_autostart` / `harness_launch_target`、`dynamic_island`（容器）、`island_metrics`、`game_fps_target_mode` / `game_fps_process`、`island_network_enabled` / `network_probe_interval_seconds`、`voice_chime_use_plugin_tts`）与每宠键 `click_show_balance`；`_RETIRED_TOP_LEVEL_KEYS` / `_RETIRED_PROFILE_KEYS` 两份清单，`Config.save()` 清前者、档案两个写入口清并集。不做一刀切：白名单里的键即使当前没人用也不动。实机副本比对：主配置 129→104、档案 35→31，其余键逐字不变。测试 +2，先红后绿；ruff 净；全量并行 `scripts/run_parallel_suite.py` 368 文件 / 7424 用例 **7409 passed / 0 failed / 15 skipped / 0 errors**（151.0 s）。未打包。详见 [docs/PR-REPORT-RETIRED-KEYS-4.4.74-2026-12-21.md](docs/PR-REPORT-RETIRED-KEYS-4.4.74-2026-12-21.md) 第二轮。
> **v4.4.74（2026-12-21，R32 追加）：清掉盘上残留的本地记忆 / 场景扮演旧键**——用户口径「清吧」（4.4.73 段遗留：真实配置里剩下的、没有任何代码再读的旧键要不要按白名单清理）。whale.8 把本地记忆与场景扮演整体交给 DSH 时退役的 6 个键——`chat_memory_enabled` / `chat_memory_auto_extract` / `chat_memory_extract_interval` 在 `config.json` 顶层，`roleplay_enabled` / `roleplay_scene` / `roleplay_cast` 在每宠档案 `config-slot-0.json`——`pet/` 下已零引用，但两份文件各自的保存都以盘上那份为底合并，不清就一直被原样写回。一条清单 `_RETIRED_MEMORY_ROLEPLAY_KEYS` 两处用：`Config.save()` 清顶层，`pet_profiles.write_profile_settings()` / `write_profile_geometry()` 清档案（档案不走 `Config.save`）。清键发生在**下一次保存**（设置页保存 / 拖动桌宠写回几何），读路径仍只读、不在启动时迁移。实机副本比对：主配置 129→126、档案 35→32，其余键逐字不变。测试 +3，先红后绿；ruff 净；全量并行 `scripts/run_parallel_suite.py` 368 文件 / 7420 用例 **7405 passed / 0 failed / 15 skipped / 0 errors**（184.6 s）。未打包。详见 [docs/PR-REPORT-RETIRED-KEYS-4.4.74-2026-12-21.md](docs/PR-REPORT-RETIRED-KEYS-4.4.74-2026-12-21.md)。
> **v4.4.73（2026-12-21，R32 追加）：点击只响不出话 / 角色包页三处 / 托盘角色名**——用户口径（五条，顺序照抄）：「1、点击桌宠为什么点击只有音效和动作不会自言自语了，这会儿又恢复了。2、角色下载完成后，不要再显示下载按钮了 3、如果同时有两个角色在下载，如果其中一个下载完成后，页面好像是刷新了一下，另一个角色的下载进度条就没了 4、系统托盘-切换角色的角色名为什么是shenshen，这里应该和桌宠右键-切换角色里的角色名一致，首次安装改名已经叫海沫了。5、角色下载完成后名字都表情角色包，不是角色包的名字」。① **点击回应不再被设置页抑制**：日志对得上——设置页开着的那半小时里几十次点击只有音效，关掉设置页立刻恢复；`window_alerts.self_talk_blocked()` 在点击回应链内只看飞行态（线程内标记 `click_response()`，不给宿主方法加参数），周期自言自语 / 提醒照旧被抑制；legacy 与 overlay 两种宿主同口径。② **已装好的包不再给下载按钮**（未在用的换成「使用这套」）。③ **并发下载不再丢进度**：一个包装完重铺清单时，另一个进行中的下载器被续用，进度条与「下载中 x/y MB（n%）」画回新卡片。④ **托盘「切换角色」与右键菜单同一个名字**（`character_menu_label`，别名优先；弹出前只重查别名，重命名后不用重建托盘）。⑤ **已安装卡片标题带包名**：「角色名 · 包名」，包名取安装凭证里的压缩包名并去掉结尾尺寸段（`dafeiyu-2.0.0-640x360.zip` → `dafeiyu-2.0.0`）；「当前使用」收紧为「活动包且桌宠当前就是这个角色」，新增徽标「已选择，切到这个角色后生效」。测试 +13（新文件 7 / 托盘 2 / 角色包页 4），先红后绿；ruff 净；全量并行 `scripts/run_parallel_suite.py` 368 文件 / 7417 用例 **7402 passed / 0 failed / 15 skipped / 0 errors**（169.8 s）。未打包（随下一版发布）。详见 [docs/PR-REPORT-CLICK-TALK-PACK-PAGE-4.4.73-2026-12-21.md](docs/PR-REPORT-CLICK-TALK-PACK-PAGE-4.4.73-2026-12-21.md)。
> **v4.4.72（2026-12-21，R32 追加）：朗读前去掉括号里的动作——配合插件 0.2.5 / 0.2.6**——用户口径：「在生成语音之前，咱们插件要做一件事，就是把回复的内容去掉括号里的内容，再给tts去生成，比如：没有，那是系统自动加载的……你眼花了吧（尾巴僵直）。删掉（尾巴僵直），只把没有，那是系统自动加载的……你眼花了吧。交给语音合成」。① **清洗**：`pet/chat_reply_voice.py` 新增 `strip_actions`（全角 / 半角括号都认、可跨行、嵌套由内向外逐层剥；**不配对的括号原样保留**；`【】` 不动；括号前的空白一起吃掉、后面接英文单词时补回一个空格），`clean_for_speech` 在 markdown 记号处理完之后调用它（行内代码里的括号不是舞台指示，先摘出去再放回）。与插件两端（`src/tts.ts` / `client/speech-text.mjs` 的 `stripSpeechActions`）逐字同口径，三处单测钉同一组固定向量。② **为什么桌宠也要剥**：桌宠按句末标点切段，句末标点后补一个尾巴动作时括号会**单独成段**（`……（尾巴卷起来夹住自己）`）——实测真实会话 13 处括号里有 2 处是这种句式，整段送去合成 = 动作被当成台词念出来；只靠插件在服务端剥不掉。现在清洗阶段就没了：不出声、不白跑一次合成往返；整条都是动作的回复拆不出句子。插件合成失败退本地 edge 时同样不念动作。**文字回复照旧带动作**（气泡里看得到），**不新增任何桌宠设置**（红线 8）。③ **能力声明**：`pet/tts/dsh.py` 每条合成请求带 `x-pet-strips-actions: 1`——插件 0.2.6 据此把「整句都是括号」的请求直接回绝（422 `tts-nothing-to-speak`）；不带头的旧桌宠（≤ 4.4.71）仍按原文合成。用能力头而不是比版本号 ⇒ **桌宠与宿主谁先升级都行**。④ **实测**：两仓契约探针（主仓 `tools/probe-speech-actions-contract.mjs`：桌宠真实切段 + 真实 provider × 插件 0.2.6 真实路由 + 真实 TTS 服务，上游换成回环假服务器）本机 10/10；`split_sentences` 每次调用 10.1 → 11.5 µs（典型回复 39 字，+1.3 µs；复测脚本 `scripts/bench_speech_cleaning.py`）。测试：`test_chat_reply_voice.py` +5、`test_tts_dsh.py` +1，先红后绿 + 断言有效性验证；ruff 净；全量并行 367 文件 / 7402 用例 7387 passed / 0 failed / 15 skipped（280.3 s）。版本 `4.4.71`→`4.4.72`（**已打包并发布 [v4.4.72](https://github.com/PangBai-x/dsh-pet-indesktop/releases/tag/v4.4.72)**）；需配合插件 0.2.6（宿主重启）——只升级桌宠时括号里的动作同样不念（桌宠自己剥了），插件侧的回绝只是兜底。**听感未确认**（要装上本包 + 重启宿主后才能听）。新建 `docs/PR-REPORT-SPEECH-STRIP-ACTIONS-4.4.72-2026-12-21.md`。
> **v4.4.71（2026-12-21，R32 追加）：`save()` 清掉盘上残留的旧语音引擎键**——用户口径：「旧键也处理一下」。豆包 / 旧版 MiMo / SAPI 三个已摘除的本地引擎留在 `config.json` 顶层的 7 个键，此前只有 SAPI 两个在 `save()` 的退役清单里：读入白名单不让它们进内存（运行不受影响），但 `save()` 以盘上那份为底合并，不在清单里的就一直被原样写回。`pet/config.py` 新增 `_RETIRED_VOICE_ENGINE_KEYS`（7 个键）并挂进 `save()` 的退役键循环；现行键（`voice_chime_voice` / `voice_chime_rate` / `voice_chime_pitch`）有测试钉住。测试：`tests/test_config_instance.py` +2（每宠档案已迁移 / 未迁移两种路径），先红后绿 + 断言有效性验证；ruff 净；全量并行 367 文件 / 7394 用例 7379 passed / 0 failed / 15 skipped（282.0 s）。本机三份配置已按行清掉（各留 `config.json.bak-20261221-retired-keys` 备份，逐字节复核）。**未处理**：同一套办法盘点出盘上另有 26–34 个已退役功能（灵动岛 / 音乐 / 余额档位 / `chat_memory_*`…）留下的无人读键，去留待用户裁定（报告第二轮「已知限制」）。版本 `4.4.70`→`4.4.71`（**未打包**，随 v4.4.72 发布）；`docs/PR-REPORT-TTS-SINGLE-RING-FALLBACK-4.4.70-2026-12-21.md` 追加「第二轮修正」一节。
> **v4.4.70（2026-12-21，R32 追加）：插件合成失败改退本地引擎——配合插件 0.2.4「一句话只认一环」**——用户口径：「这样吧，插件那边不再需要edga，删掉吧。如果档未绑定tts，就直接走语音合成链首，失败重试3次，还错就不再按供应商顺序逐个回退，直接走桌宠edga。如果档绑定了tts，那就档tts失败重试三次，回退桌宠edga，档绑定tts不再添加多个，只能设置一个即可。这样也能解决问题吧」。① **取证**：BreezeBlue 账号的合成历史（`GET /v1/history`）显示送去合成的音色 id 一直是设置里的那一把（机灵版 → 12-19 起迷糊版），83 条成功请求延迟 p50 3.1 秒 / p90 10.8 秒，另有约 10 条卡满 30 秒——「没设置过的音色」来自插件逐环回退（卡满就换 MiMo / Edge），不是参数发错。② **桌宠改动**：`pet/tts/dsh.py` 停链结论只剩 403 `tts-disabled`（`VERDICT_CODES` 四个码 → 一个）；502 `tts-failed`（插件同一供应商重试耗尽）/ 503 `tts-unavailable` / 404 `tts-cache-miss` 改抛 `DshTtsError`，服务层照常退本地 edge 并冒泡说明——改前 502 被当成结论，只出文字、本地引擎明明可用也不出声。给用户看的分类新增「插件合成失败（重试后仍失败）」「插件里这家供应商刚失败过，冷却中」。`REQUEST_TIMEOUT_S` 35 秒不变，含义改为「比插件一句话的总预算 30 秒略长」。③ **实测**：两仓契约探针（插件真实路由 × 桌宠真实 provider，回环 HTTP；主仓 `tools/probe-tts-fallback-contract.mjs`）本机 9/9——首次卡第二次好 → 桌宠 12.34 秒拿到音频；一直卡 → 插件 4 次后 30.01 秒回 502、桌宠拿到结论（< 35 秒）；秒失败 0.02 秒回错、冷却期内不碰上游；档关闭仍是 `TtsRefused`。测试：`test_tts_dsh.py` +5、`test_tts_slot_chain_e2e.py` +1 并反转「整条链失败只出文字」用例；ruff 净；全量并行 367 文件 / 7390 用例 7375 passed / 0 failed / 15 skipped（282.8 s）。版本 `4.4.69`→`4.4.70`（**未打包**，随 v4.4.72 发布）；插件 0.2.4 要宿主重启才生效。新建 `docs/PR-REPORT-TTS-SINGLE-RING-FALLBACK-4.4.70-2026-12-21.md`。
> **v4.4.69（2026-12-19，R32 追加）：对话图片回显 + 语音绑定气泡 + 输入光标定位 + 音色对账**——用户口径：「4、ai对话里应该显示发送的图片，下面是问题图片点击后放大，像dsh-web里那种呈现方式。5、文件解读、AI对话里聊天。并没有遵循语音念完气泡才消失，整个过程中不可互动的规定。检查下还有其他地方有没有纰漏。6、AI对话输入框光标不能定位，比如：你好呀，今天天气怎么样。如果我想改成明天，需要把今天天气怎么样删除，重新写明天天气怎么样，不能定位到“今”这个字后面 7、偶现音色与设定不一致。甚至有时候是tts的声音，但不知道这个tts是插件那边的还是桌宠这边的。这一条是我另一台电脑连这台电脑测试时出现的」。① **对话图片回显**：`ChatMessage` 新增 `images`（本地路径，空不落盘）；发送时把附件图复制进 `<配置目录>/chat_attachments/<session_id>/`（composer 清附件会删剪贴板临时图），`MessageBubble` 正文下插缩略图行（`ChatImageThumb`，最长边 180 只缩不放、解码带 LRU、手型光标），点击开 `ChatImageViewer`（原图 + 滚动，点击 / Esc 关闭）——与 DSH Web 同一种「缩略图 → 点击放大」。② **语音绑定气泡**：`window_alerts.show_speech_bound_bubble()` / `speech_bound_finished()`——开了「念出回复」时，AI 对话回复（`PetChatLink.reply`）、文件解读、直播回复与主动消息的气泡都随语音寿命：起播即进点击互动门禁（全程不可互动），最后一句念完才收；没开朗读照旧定时收。绑定与否只认**订阅了「回复完成」的自动朗读器**（`reply_speech_pending`，`start()` 登记 / `stop()` 注销）——聊天窗那颗 🔊 的手动朗读器常驻且永远启用，不算（推送后自查修正：否则默认配置下只要聊天窗开着，每条回复的气泡都会空等到兜底时长）；直播 / 主动消息问各自投喂的那个朗读器（`reader_will_speak`）；speak 句「受理但不会出声」的每个出口都回报，关掉「念出回复」与「停止朗读」都放行绑定气泡（`speech_bound_release_all`）。排查其它出声口：报时 / 节日 / 自言自语本就只出声不出回复泡，取件回复已走 `_present_live_reply`，无需再改。③ **输入光标**：offscreen 复现是默认行为本来就对，判定为 Windows 首次点击 / 输入法激活态下没把点击落成 caret 位置；防守式补一手——`AttachmentTextEdit` 改 `StrongFocus` 并在 `mousePressEvent` 里显式 `setTextCursor(cursorForPosition(...))`，快捷对话 `QuickChatBubble` 装事件过滤器同样显式定位；Shift / Ctrl 在手时不抢（选区 / 菜单照旧）。④ **音色对账（桌宠 + 插件各记各的）**：本机语音链 `breeze → mimo → Edge 兜底` 且两个档都没绑 TTS。三条会让音色「跳」的路：插件任一环失败一次就冷却 60 秒且后续环成功零日志；桌宠 `/pet/v1/tts` 遇非结论错误（超时 / 反代 5xx / 连接抖动）**静默退本地 Edge**（「不知道是哪边的 TTS」多半就是它，桌宠超时与插件单环超时相等、主环一挂死必然抢跑）；归属只带 `session_id` 或 `entry` 二选一，会话映射过期就按「未绑档」走。桌宠侧：请求**一直带入口**；`REQUEST_TIMEOUT_S` 30 → 35（比插件单环超时略长，让插件自己按链退到下一环，整段回复同一把音色）；每句记 `语音来源：DSH 插件语音合成 · 环「x」(id) · 缓存命中/新合成`；退本地引擎时记 warning 并冒泡一次「DSH 语音合成没成功（请求超时），这句改用本地语音」（红线 7：降级不静默）。插件侧（主仓 `pet-suite`）：会话不在映射里时退到请求给的入口（TTS / STT 同口径）；冷却分快慢失败（5 秒内回错只冷却 10 秒，撞满超时才 60 秒）；响应新增 `ringName`；新增 `GET /pet/v1/debug/tts-trace`（最近 60 次合成的「谁念的 / 为什么不是链首」留痕）。**未打包**；插件侧改动要宿主重启才生效。
> **v4.4.68（2026-12-19，R32 追加）：程序/产物名统一为 dsh-pet-standalone**——用户口径：「咱们桌宠安装好后，程序名字是whale-pet-standalone-webm-chat，把他改成dsh-pet-standalone。发布的包名字也改」。① **产物名**：`build_onedir.ps1` 变体表 webm-chat 的 exe/onedir/便携包改为 `dsh-pet-standalone`（gif-chat → `dsh-pet-standalone-gif-chat`）；Inno `MyAppShortName` / `MyAppExeName` / `MyAppDisplay` / `MyAppDir` / `OutputBaseFilename` 改为 `dsh-pet-standalone(-setup.exe)`；Linux/macOS 构建脚本与 workflow 的包名/artifact 名同步改 `dsh-pet-standalone-*`。② **数据目录与凭据不改**：配置目录、自启值名、凭据服务名、归属标记仍是 `whale-pet-standalone*`——升级后旧配置/已下载素材/DSH 口令都在，不与上游 `dsh-pet-standalone*` 或源码运行目录撞车；`build_onedir.ps1` 的 smoke 测试改用变体表里的 `DataDir`（不再拿产物名当配置目录名，否则误报没拿到 settings.lock）。③ **升级安装**：Inno `StopRunningAppQuiet` 同时结束新旧 exe 名（旧版升级时旧 exe 可能还在跑，否则 MoveFile 报错误代码 5）；更新器优先新安装包名 `dsh-pet-standalone-setup.exe`，旧名仍认一版。测试：`test_fork_identity_isolation.py` 改为断言新产物名 + 数据目录仍旧名，并补旧资产名回退用例；ruff 净。版本 `4.4.67`→`4.4.68`（未打包）。
> **v4.4.67（2026-12-19，R32 追加）：xiaoke 素材包适配上架 + dafeiyu 改名 + 打包脚本包名回退**——用户口径：「1、桌面上我下载了个xiaoke-1.0.0-640x360.zip……如果适配把他也发布到咱们的assets-v1里，作这个素材包上游作者是ZhangAo1999，注明一下。2、把咱们已经发的deepseek-2.0.0改名为dafeiyu-2.0.0-640x360」。① **xiaoke 适配**：原包是上游 webm 源格式（13 段 640×360/24fps VP9 Alpha），`turn/` 为空（运行时按 idle 的「东张西望」回退），而我们的 core 闭包要求 turn 类动作——补 `videos/turn/东张西望_转向.webm`（复制自 idle/东张西望）后转无损帧序列（14 段，57.5MB webm → 106.6MB webp），`build_character_pack.py`（core 11 段 / extra 3 段，发布门全过）→ `merge_pack_archives.py` 出 `xiaoke-1.0.0-640x360.zip`（101.9MB，sha256 `f066f2d9…`，真实安装 14 段 + core 闭包 + 采纳闸门全过）。② **授权与署名（必须保留）**：xiaoke 是 **CC BY-NC-SA 4.0**，原作者 **ZhangAo1999 · 小克资源包**（https://github.com/ZhangAo1999/dsh-pet-indesktop-xiaoke）；角色视觉参考 ZipZipPipe 的 Claude 拟人设计，GPT 图像工具与 MiniMax H3 生成，第三方权利与 H3 条款单独适用；本副本修改 = 转无损帧序列重新打包 + 补 turn 段。Release `assets-v1` 已上传 `xiaoke-ASSET-LICENSE.md`，Release 正文与包内 `manifest.json` 都带署名。③ **dafeiyu 改名**：Release 资产 `deepseek-2.0.0.zip` → `dafeiyu-2.0.0-640x360.zip`（内容不变，sha256 `263b58e4…`），`packs-index.json` 同步。④ **打包脚本修**：`build_character_pack.py` 只认 manifest 的 `display_name`，上游格式写的是 `name`（包名会退化成目录名）；抽 `_pack_name()`（display_name → name → 目录名）并补 `tests/test_build_character_pack.py`。验证：ruff 净；`test_build_character_pack.py + test_merge_pack_archives.py` 14 passed；发布门与真实安装均过。版本 `4.4.66`→`4.4.67`。
> **v4.4.66（2026-12-19，R31 追加）：版本自检 + 安装器先停进程 + LOL 全屏热键回退 + 静音/纯截图发送 + 回复朗读同缓存 + 托盘「全屏时自动隐藏」**——用户口径：「1、dsh联动插件版本号也正常迭代，桌宠启动时，如果勾选了dsh联动，先检查插件版本是否需要更新。2、桌宠的下载并安装会报错，是因为当时桌宠在运行状态吧。3、像腾讯视频、LOL在全屏状态时，桌宠会被覆盖，没有在最上层显示。这个修复难度大不大，如果风险高可以不修。但是在lol全屏时，桌宠录音、发送等热建失效，腾讯视频正常，这个要修。4、未录制语音直接截图并发送时，会附带一句你好。普通发送估计也是。改成没录制时发送提示无可发送内容，截图并发送只发送截图。5、发送后桌宠的语音回复好像和dsh-web的朗读不是同一条吧……应该保持桌宠的回复、Ai对话里的朗读按钮、dsh-web里的朗读按钮共用同一条缓存，避免浪费时间和额度。6、桌宠系统托盘右键把全屏时隐藏加，方便快速设置」。① **DSH 联动插件版本自检**：`DshMonitor.bridge_link_stale()` 在「`link:` 目标不是当前内置目录」之外补「已安装版本（`node_modules/@dsh-pet/bridge/package.json`）≠ 内置版本」也判陈旧，读不到版本不误判；勾选联动时启动即自检刷新安装（桥接插件版本保持 0.2.0，仅桥接插件自身需要适配 DSH 变化等改动时才迭代版本号）。② **安装器不再因桌宠运行报拒绝访问**：`packaging/dsh-pet.iss` 抽 `StopRunningAppQuiet()`（`taskkill /F /T /IM` + 重试等待），新增 `PrepareToInstall()` 安装前静默结束运行中的桌宠，失败中文报错中止安装；`pet/update_settings.py` 启动安装器成功后退出自身。③ **LOL 全屏热键回退**：LOL 以高完整性/独占全屏运行，UIPI 屏蔽普通权限进程的 `WM_HOTKEY`（腾讯视频正常）——`pet/platform_win.py` 新增 `WH_KEYBOARD_LL` 低级键盘钩子（只读不吞键、恒 `CallNextHookEx`），`GlobalHotkeyService` 在 `RegisterHotKey` 成功的组合上再挂钩子兜底、过滤自动重复、与 `WM_HOTKEY` 0.25s 去重防双触发，钩子安装失败告警一次并降级，`RegisterHotKey` 占用失败不挂钩子；**全屏置顶不修**（独占全屏 + 反作弊下 `WS_EX_TOPMOST` 无效，风险高）。④ **没录到语音不再幻觉「你好」**：`pet/voice_input.py` 新增 `wav_has_speech()`（PCM ≥100ms 且峰值 ≥200），静音/过短录音丢弃不进待发送；普通发送提示「无可发送内容」，截图并发送只发截图（`_dispatch_screenshot_only`）；`DshBackendProvider.send_voice` 允许无 audio 纯截图；插件 `/voice` 无 audio 时不走 STT 链/闸门、content 为「请看这张截图。」。⑤ **桌宠 / AI 对话 / Web 朗读共用同一条 TTS 缓存**：语音回复朗读此前不带会话归属（落 `main_entry()`），与 Web 按 session 解析的档/环不一致；改为经 `reply_session_id()` 透传会话到 `speak(session_id=...)`，且 `_Worker` 正文被工具活动打断时补换行对齐 Web `blocksText` 的 `join('\n')`，两端同文同环同键命中同一缓存。⑥ **托盘「全屏时自动隐藏」**：legacy `_build_tray` 与 overlay `_refresh_tray_menu` 在「鼠标穿透」后加可勾选项（仅 win32），写既有键 `auto_hide_fullscreen` 并即时生效、`aboutToShow` 回读同步。版本 `4.4.65`→`4.4.66`（未打包，随 v4.4.72 发布）。
> **v4.4.65（2026-12-18，R31 追加）：点击互动门禁也挡点击音效 + 崩溃取证钩子**——用户口径：「这个互动门禁没有吧点进音效也失效，点击时依然有音效」「这个是你之前问我要的另一台机器的崩溃信息」。① **门禁挡住点击音效**：4.4.64 的点击互动门禁只挡在 `_on_click`（动画/气泡/朗读），而 legacy 点击音效在 `mouseReleaseEvent` 里先于 `_on_click` 播放（实机日志 `播放音效 … caller=window.py:3252`）→ 语音/气泡被忽略了但每点仍响。现在 legacy `mouseReleaseEvent` 的点击分支在播放音效 / 气泡快捷对话 / 每日一签提示之前先查门禁，命中则整次点击静默忽略；overlay 侧原本已在 `mouseReleaseEvent` 开头挡住。② **崩溃取证**：启动时启用 `faulthandler` 把致命错误（段错 / abort）的全部线程栈写到 `<配置目录>/pet-crash-<pid>.log`，并把 `sys.excepthook` / `threading.excepthook` 挂到主日志；退出事件循环后记一行「事件循环结束（退出码 X）」，用于区分正常退出与日志戛然而止的静默终止；任何一步失败静默降级。③ **另一台机器 07:20 崩溃取证分析**：日志显示该机装的是 4.4.62 或更早（`http-405` 当结论停链、`.wav` 走 SAPI 与 `.mp3` 走 edge 交替、无点击门禁），无 WER / 无 dump / 门锁残留 ⇒ 非 Python 异常也非正常退出；设置进程隔离不会终止主进程（设置页只是独立子进程写盘，主进程 watcher 重载，已由代码核实），最可能触发面是旧版预缓存线程的 SAPI COM 路径或外部强杀；4.4.63 已加固 COM 收口、4.4.64 已删除 SAPI，建议该机直接升级。版本 `4.4.64`→`4.4.65`；**已打包并发布 [v4.4.65](https://github.com/PangBai-x/dsh-pet-indesktop/releases/tag/v4.4.65)**（Windows 安装包/绿色包 + Linux x86_64 + macOS arm64，共 4 资产）。
>
> **v4.4.64（2026-12-18，R31 追加）：删除 Windows 本地语音（SAPI）+ 点击互动门禁 + 删 AI 对话热键 + 关闭彩蛋后菜单真隐藏**——用户口径：「把本地语音这个删了吧，不要了，edga失败就直接文字。同时排查dsh正确链接时下点击过快会不会导致插件的tts合成也会出现这样的情况」「删除ai对话热建」「关闭显示菜单后，桌宠右键菜单还有"厉害了我的鲸"这一项」「点击宠物时，语音什么时候生成读完、什么时候此条消息气泡消失，之间再点击桌宠不产生新互动」。① **SAPI 彻底删除**：`pet/tts/sapi.py` 删除、注册表与设置页 sapi 行（音色/语速）删除、`voice_chime_sapi_voice` / `voice_chime_sapi_rate` 退役（保存时清理）、`comtypes` 依赖移除；本地链只剩 edge，edge 失败直接出文字（不再回退另一种本地语音——此前快速连点时 edge 偶发失败会掉到 SAPI，导致一句 edge 一句 SAPI）。② **点击互动门禁**：点击宠物后从语音开始生成到「语音读完 + 这条气泡消失」之间，再点桌宠不产生新互动（不动画/不响点击音/不弹新气泡/不发起新合成），轮询 80ms 收敛（安全上限 600s）；语音是否读完以进程内唯一音频通道空闲为准。DSH 已正确连接时音频通道单飞串行、链首固定 dsh（插件明确结论停链只出文字；405 等非结论错误才回退 edge），点击过快不再叠加新请求。③ **删除 AI 对话热键**：`hotkey_open_chat` 退役（保存清理），设置页快捷键只剩「看看屏幕 / 截图提问 / 语音三件套」；右键/托盘 AI 对话入口保留。④ **关闭「显示彩蛋」= 右键菜单整项移除**：原先只是置灰仍显示「厉害了我的鲸」；菜单编辑器预览同步隐藏、重新打开开关即恢复。版本 `4.4.63`→`4.4.64`（未单独打包，随 4.4.65 发布）。
>
> **v4.4.63（2026-12-18，R31 追加）：DSH 非结论 HTTP 错误（405）改回退本地 TTS + 台词语音预缓存线程 SAPI COM 收口**——用户反馈：「填了dsh地址，如果报405合成失败，他就不会回退本地tts，只出文字」「程序发生了一次崩溃，崩溃点在『外部保存设置 → 台词语音预缓存（音频文件生成）』这个流程中」。① **405 回退本地**：DSH 语音合成 provider 只把插件明确结论的错误码（`tts-disabled` / `tts-failed` / `tts-unavailable` / `tts-cache-miss`）当停链结论；405 `method-not-allowed`（DSH 未挂 pet-suite 路由 / 端口被别的服务占着）以及 404、401、非插件错误包 5xx 等改为普通失败，服务层照常回退本地 edge / sapi 出声。② **预缓存崩溃加固**：台词语音预缓存线程退出前配对释放 SAPI COM（与合成 worker 同纪律）；SAPI 合成在 `finally` 里当场置空 COM 引用（异常 traceback 延后跨线程回收 STA COM 代理可能原生崩溃）。崩溃转储未拿到，此条为可疑路径加固。版本 `4.4.62`→`4.4.63`（未单独打包，随 4.4.65 发布）。
>
> **v4.4.62（2026-12-18，R31 追加）：TTS 总开关删除（各功能用自己的语音播报开关）+ 未配 DSH 时 edge 失败落 SAPI 兜底 + 全屏自动鼠标穿透修复**——用户口径：「TTS-语音开关可以删了。好像所有发声的功能都有语音播报的开关，你看下是不是，如果是的话，这个总开关就删了吧，用每个功能的开关来控制。我另一台电脑安装桌宠后，没有配置dsh，点击桌宠时提示语音合成失败，好像并没有使用桌宠自带的edga」「而且我全屏时，全屏自动鼠标穿透也没生效」。① **TTS 语音总开关删除**：六个发声功能各自已有开关（报时 `voice_chime_enabled`、节日 `festival_reminder_speak`、抽签 `divination_speak`、待办 `todo_reminder_speak`、点击台词 `self_talk_speak_enabled`、回复朗读 `chat_reply_voice_enabled`），D86 的 `voice_enabled` 总开关冗余——设置页 TTS 域不再有「语音」总开关、TTS 域只剩「本地语音引擎」一组；配置默认值 / 归一化不再出该键，旧配置残留值保存时清掉且运行期不再生效；各功能是否出声只看自己的开关。② **未配 DSH 语音合成失败排查 + SAPI 兜底**：构建产物实测含完整 edge-tts、未配置 DSH 时默认链 `edge → sapi`（跳过未注册的 dsh），edge 合成成功；另一台机器的具体失败日志未拿到（外部网络 / 被拦无法本机复现），加固为 `sapi` 进入 fallback 链——edge 失败时自动落 Windows 原生语音兜底，不再直接报「语音合成失败」。③ **全屏自动鼠标穿透不生效修复**：overlay 刷新设置时未同步 `_auto_hide_fullscreen`（运行期关自动隐藏后仍走隐藏）；全屏探测门 / 共享 watcher / 共享广播逐窗过滤都只看 `auto_hide_fullscreen`（隐藏关 + 穿透开时不探测不扇出）；隐藏分支前清残留穿透标志，全屏中切换两项开关立即收敛——三处均改为认「自动隐藏或穿透」，隐藏优先口径（同时开自动隐藏时按隐藏处理，要用穿透须关闭自动隐藏）不变，提示文案同步改准。版本 `4.4.61`→`4.4.62`（未单独打包，随 4.4.65 发布）。
>
> **v4.4.61（2026-12-17，R30 追加，当日更正 key 口径）：TTS 回退开关删除 + 截图翻译 key 密文回填/眼镜明文 + 出厂空供应商 + 作者账号换成机主 + DSH 地址初次安装留空**——用户口径：「1、tts-失败自动回退开关删除，默认就是这样不需要开关。2、截图翻译里不显示key。4、作者账号里，把里面的都替换成我的，我的bilibili id是367752855，第二个bilibili留空，抖音是64694387318，做成链接形式的，github是PangBai-x，只保留上游的github号，并明确是原作者。5、新安装桌宠，截图翻译里会有供应商1、2空的，正常应该一个都没有，用户需要的话会自行添加」「dsh链接里初次安装也应该是空」。① **TTS 失败自动回退开关删除**：设置页不再有「失败自动回退」行，`voice_chime_tts_fallback` 从默认值 / 功能清单移除（旧配置残留值保存时清掉、运行时忽略），主后端失败总是回退后备 edge。② **截图翻译 key 密文回填 + 眼镜按钮**：已保存的 key 以打码形式回填到输入框，点框尾眼镜按钮切明文、再点切回密文；所见即所得——填新值保存 = 替换，清空保存 = 删除，没动过 = 不碰（钥匙串读不出来时不会误清）。机主原话「截图翻译里不显示 key」指的是**此前连密文都不回填、眼睛按钮自然没用**，不是要删掉显示与明文切换——已按澄清更正。③ **作者账号**：BiliBili `@367752855`、GitHub `@PangBai-x` 做成可点击链接（账号名与外链按钮），抖音 `@64694387318` 不做链接（纯文本账号 + 复制按钮，无外链按钮），第二个 BiliBili 留空不显示；上游只保留原作者 GitHub `@MerZlin` 并标注「原作者」。④ **截图翻译出厂零供应商**：`translation.providers` 默认 `[]`，新装不再出现「供应商 1、2」空卡；旧版默认两家空账号的存量配置读入时丢弃。⑤ **DSH 地址初次安装留空**：`chat.dsh.base_url` 默认 `""`，设置页空框显示、留空保存仍为空；运行时仍解析为同机默认 `http://127.0.0.1:3001`（旧默认 3080 迁移不变）。⑥ **卸载提示中文化**：卸载过程四处面向用户的提示框（桌宠仍在运行 / 是否保留个人设置 / 清理未完全成功 / 无法运行清理程序）由英文改为中文；`dsh-pet.iss` 改存 **UTF-8 with BOM**（Inno Setup 6 按 BOM 判定 UTF-8，无 BOM 中文会乱码），`Log()` 技术日志仍英文。**已发布 Release**：[v4.4.61](https://github.com/PangBai-x/dsh-pet-indesktop/releases/tag/v4.4.61)（Windows WebM Chat 安装包 + 绿色包；2026-12-18 起三端只保留 Chat 变体，非 Chat 变体资产已删除）。
>
> **v4.4.57（2026-12-17，R23 追加）：退出后恢复主宠 + 起名只问一次**——用户真机反馈：「退出后，每次打开都需要设置名字，而且设置名字时显示的是给 shenshen 起个名字，应该是给桌宠起个名字」。① **退出不再清空主宠**：单窗（`len(shell.instances) <= 1`）右键「退出」改走退出应用（`shell.request_app_quit()`），保留活跃集合，下次启动主宠自动复活；多窗时仍只收口本窗，托盘逐只「退出这只」路径不变。② **起名只问一次**：overlay `_restore_slot0` 与 legacy `spawn_pet` 生成前先读 `character_alias`——已有别名直接沿用、不再弹框；从未起名才弹框并写 `character_aliases`（取消仍不生成、不写盘）。③ **文案**：起名对话框与右键「重命名角色」改为「给桌宠起个名字」，不再露出内部 id `shenshen`。
>
> **v4.4.56（2026-12-17，R23 追加）：全新安装默认无桌宠，托盘右键生成并起名后才出现**——用户口径「桌宠要改成安装后打开只有系统托盘，桌面没有桌宠，需要托盘右键生成，起名桌面上再出现」。`pet/pet_profiles.py` 的 `load_active_set` 在 `overlay-active-pets.json` 缺失时由 `(0,)` 改为 `()`——全新安装首启零活跃宠，只剩系统托盘；托盘右键「生成 / 恢复 slot0」先起名（`QInputDialog.getText`，存 `character_aliases`）再上屏，取消即返回不写盘、不上屏。老用户已有活跃集合文件者不变；不新增配置键、不动设置面。
>
> **v4.4.55（2026-12-16，R23 追加）：素材包可以随便改名（含中文），「还没发布」不再说成网络故障**——用户口径：「为什么不能试中文，我想做成，桌宠-角色与素材里可下载的角色包名字是 shenshen-2.0.0-base-640x360.full，如果改成鲸鱼娘女仆标清2.0.zip，那可下载里应该也是这个名字，而不是标清角色包2.0。而且现在咱们还没有发布这个包，可下载里应该没有这个包才对啊，为什么现在会有」。① **包的身份搬进包内**：`part.json` 现在自带 `version`/`variant`（打包脚本与合并工具都写），安装端先读它、读不到才退回按文件名解析（老包兼容）。原来版本/变体只能从文件名反推——改名成中文就得到 `0.0.0`，清单写错版本、安装目录变成 `0.0.0-base-640x360` 并与已装的那套并存。② **压缩包名保留 Unicode**：`pd.pack_archive_name()` 替掉给 `.exe` 用的 ASCII 白名单（`updater._safe_filename`，中文会被整段换成 `_`），只清路径、Windows 非法字符、首尾点/空格与保留设备名——下载页标题、落盘文件名、安装凭证三处同一个中文名。③ **「本地文件安装」不再看文件名**：`archive_identity()` 按包内身份定向，`鲸鱼娘女仆标清2.0.zip` 也能装进 `shenshen/2.0.0-base-640x360`（文件名与包内身份打架时拒绝猜）。④ **空清单是合法状态**：`packs: []` 以前被当错误抛，设置页显示「暂时拉不到素材清单 / 网络不通」——把「我们还没上架」说成「你网络坏了」；现在「可下载」里**只剩一行「从本地安装」**（没有任何包卡片，也没有多余提示行——用户口径「这里应该什么都没有才对，只有一个从本地安装才对」）。⑤ 本仓库 `packs-index.json` 先置空推到 `main`（当时确实还没发布；旧清单是 fork 时从上游抄来的七分件条目、下载地址指上游，所以之前还能看到「标清角色包」——已推空并 purge jsdelivr 缓存），随后发布时重新生成单整包条目，最终定名 `deepseek-2.0.0.zip`（**GitHub Release 资产名只收 ASCII**——实测中文名会被洗成 `2.0.0.zip`/`default.zip`，所以改用 ASCII 名）：Release 资产 `deepseek-2.0.0.zip`，清单 `file` 同名，下载地址指向 `assets-v1` Release（含两条镜像）。
>
> **v4.4.54（2026-12-15，R23 追加）：素材包改成**一个整包**，下载页显示压缩包名**——用户口径：「素材包是 extra1-6、core。能不能把这几个直接合成一个压缩包……桌宠里可下载素材包名字直接显示拉取到的压缩包的名字，不用分一键下载全部和逐个下载了」。① 新增 `scripts/merge_pack_archives.py`：把同一版本的 core + extra1..N 合并成一个 `<id>-<ver>-<variant>-<WxH>.full.zip`，**每段 clip 的 part 归属原样保留**（core 还是 core、extra3 还是 extra3）——激活闸门按 `part == "core"` 找交互闭包，而已经装过旧分件的目录要能原地重装合并包（同名 clip 的 part 与 content_sha 都没变 = 幂等重装；压成统一的 `extra` 会被「分件归属冲突」拒掉）。合并沿用源分件的 zip 时间戳，同一批分件合并两次 sha256 完全一致（可复现发布）。② 下载页：一个包一张卡，**标题就是压缩包名**，一个「下载（N MB）」按钮；「一键下载全部」与逐分件的「分件明细」整块去掉。③ 「已安装」判定改看安装凭证的 sha256（整包形态下分件名是 `full`，而索引里的 parts 是 `core/extra1…`，按名比会判成未安装、引导用户重下 1.4GB）；老分件形态仍按分件名判断。④ 清单地址从上游改指本仓库 `PangBai-x/dsh-pet-indesktop`（素材包由我们自己发布），`packs-index.json` 换成单整包条目并带 `file`/`clips` 字段。发布动作：把 `dist-packs/shenshen-2.0.0-base-640x360.full.zip` 传到自己仓库的 `assets-v1` Release，再把 `packs-index.json` 推到 main。
>
> **v4.4.53（2026-12-14，R20 追加）：修好百度大模型文本翻译的两种失败**——① 官方接口把 ``salt`` 当 **uint64** 解析（文档写「字母或数字字符串」是误导）：桌宠原来发的 32 位十六进制串会报 `53001 parse json body error`；现在改发 JSON 数字、签名仍用同一串十进制文本。② 用户在设置里填的是控制台的 **API Key**（官方文档推荐）而不是 sign 用的「密钥」：sign 失败（`54001`）时自动用同一份值走 `Authorization: Bearer` 再试一次，两种凭据都能用。错误提示现在带上服务端 `error_msg`，不再只给一个数字码。
>
> **v4.4.52（2026-12-14，R25 追加）：「检查更新」改查本仓库（`PangBai-x/dsh-pet-indesktop`）的 Releases**——用户口径「检查更新换成咱们自己的仓库」。此前查的是上游 `MerZlin/dsh-pet-indesktop` 的发布页：上游一发新版，fork 就会被提示「有新版本」，装上去等于把 fork 换回上游（此前没出事，只是因为 fork 的版本号一直比上游大）。判的是**已发布的最新 Release** 的版本号（不含草稿和预发布），和代码提交无关——推送 main 不会产生 Release。拿不到发布信息时照实说原因：更新源明确回「没有」= 仓库是私有的或还没发布过版本，不再笼统提示「请检查网络」。上游仓库仍只用于角色包清单 / 素材下载，和右键菜单的「GitHub 项目页」。**现状**：本仓库目前是私有的，所以现在点「检查更新」会提示「更新仓库是私有的，或还没有发布过版本」；仓库公开、并发布带安装包的 Release 之后才会正常工作。
>
> **v4.4.51（2026-12-14，R8 追加）：勾选「以管理员权限运行」后不再多出一个控制台窗口**——源码运行（`python -m pet`）时，提权重启用的是同一个控制台解释器，Windows 的 `runas` 会为它**新开一个控制台窗口**，桌宠旁边就多出一个黑框。现在提权子进程优先改用同目录的 `pythonw.exe`（没有控制台），提权后只剩桌宠窗。顺带补上安装版的缺口：`packaging/pet_entry*.py` 之前没有登记提权分流，打包后的程序勾这个开关其实不生效；现在两个冻结入口都在 `import pet.app` 之前分流（和源码入口同口径）。
>
> **v4.4.50（2026-12-14，R20 追加）：截图翻译可添加「百度大模型文本翻译」**——用户口径「通用文本翻译额度太少了」。设置 → 功能 → 截图翻译的「添加供应商」里多一项「百度大模型文本翻译」：走百度 `/ait/api/aiTextTranslate`（JSON，`model_type=llm`），与通用版共用同一套 AppID/密钥签名，但是**独立服务、独立额度**，要先去百度翻译开放平台开通；链上位置照旧按列表顺序，和通用版可以同时挂、互为后备。出厂默认仍是通用版 + 阿里云两张空卡，不会凭空多一张。单次分块 1800 字符（官方建议 ≤2000、上限 6000）。
>
> **v4.4.49（2026-12-14，R23 追加）：版本号改写成 v4.4.N（内容同 v4.4.0-whale.49，只换写法）**——用户口径「桌宠的版本号不要whale.49了，直接写成v4.4.49」。前两段跟上游（4.4），第三段是 fork 序号，每合并一笔功能改动 +1；三段各自是十进制整数、不进位（4.4.99 之后是 4.4.100——更新检查按段比数值，不需要「满 100 进一」）。上面各条说明里的 `v4.4.0-whale.N` 是当时的写法，对照关系就是 `whale.N` = `4.4.N`。装着旧写法的构建（`4.4.0-whale.49`）仍会被 `4.4.49` 及之后的版本判为可更新。
>
> **发布状态**
>
> - **上游最近正式发布：v4.3.4（2026-10-19）**。Release 永久地址：[`releases/tag/v4.3.4`](https://github.com/MerZlin/dsh-pet-indesktop/releases/tag/v4.3.4)，产物清单与校验值以该页面为准；说明文档见 [`docs/RELEASE-v4.3.4.md`](docs/RELEASE-v4.3.4.md)。
> - **v4.3.4 换回了「每块屏一张合成窗」**：条件是多块屏**且任一块屏的缩放不是 100%**（并且开着「允许桌宠跨屏」）。原因是 v4.3.3 那张铺满整个虚拟桌面的合成窗只能有一个 DPR：混合缩放下 Windows 按「窗口大部分落在哪块屏」定倍率，必有一侧被按错倍率画到可见区外（#307）；两块屏缩放相同但不是 100% 时，Qt 又对**负原点屏**报「原生原点 + 逻辑宽高」的混合坐标，单窗把这份错位当真，屏与屏之间凭空多出空洞（#310）。每张窗只落在自己那块屏上，这两个坐标问题都不再参与运算。**多块屏缩放全是 100% 时仍是单窗**，行为与 v4.3.3 一致。
> - **v4.3.4 同时修的同类缺陷**（按模式收口，不是单点补丁）：点击台词不朗读（三个读配置的地方都读了主配置，每宠键取不到）、换音色/语速后旧句子永不重合成（缓存键不是实际合成输入的指纹）、待办与报时提醒「气泡没送出却已盖戳」（之后不再补）、帧率采集攒满自己的 ETW 会话（`error 1450`）、跨屏拖过去的位置不落盘（v4.3.3 回归）、每日待办跨午夜漏提醒、副屏右键菜单写主窗控制器等。**新增**：三个动作的**全局快捷键**（设置 → 互动 → 快捷键，默认不绑）与设置页 **Ctrl+F** 直接搜。
> - **跨屏能力已在真双屏上验证**：本机主屏 2560×1440@170Hz + 左侧副屏 1920×1080@60Hz（负坐标）实测跨屏拖拽、边缘探头、设置说明均正常；**混合缩放本机验到 125%**（副屏改 125% 时窗口数翻转、坐标探针对得上），**100% + 150% 这类组合仍未实机验证**——本版按每屏一窗处理，但那条路上的另一个未结案项见下一条。
> - **仍未结案**：[issue #286](https://github.com/MerZlin/dsh-pet-indesktop/issues/286) 报告的 Windows 11 + 150% DPI 下桌宠不可见、鼠标整屏失效，原因**仍未定性**，本版不含其修复。
> - 发布形态为 **onedir 目录打包**，Windows 提供 Inno Setup 安装包（`.exe`）与便携 zip：启动时不再像 onefile 那样解包到 `_MEI*` 临时目录；配置、日志与功能缓存仍会正常写入数据目录。
> - **fork 发布**：旧 Releases（v4.4.61 / v4.4.65 / v4.4.72 / v4.4.77）已于 2026-12-22 撤回删除（旧版均为自建测试下载，许可证统一为 AGPL-3.0-or-later，历史重置为单条初始提交）；当前本仓**没有软件 Release**（4.4.78–4.4.83 的改动已并入当前源码，v4.4.83 未打包、未发 Release；素材 Release `assets-v1` 保留）。
> - 各版本摘要与历史见 [版本与变更历史](#版本与变更历史)。

## 目录

- [下载与版本选择](#下载与版本选择)
- [安装、升级与卸载](#安装升级与卸载)
- [快速开始](#快速开始)
- [功能概览](#功能概览)
- [使用教程](#使用教程)
- [AI 对话使用教程（Chat 版）](#ai-对话使用教程chat-版)
- [动画素材与自定义角色](#动画素材与自定义角色)
- [配置、隐私与安全](#配置隐私与安全)
- [已知限制](#已知限制)
- [反馈与求助](#反馈与求助)
- [项目来源与素材声明](#项目来源与素材声明)
- [许可证与致谢](#许可证与致谢)
- [版本与变更历史](#版本与变更历史)
- [开发者与贡献](#开发者与贡献)

---

## 下载与版本选择

正式发布时请以 [Releases](https://github.com/PangBai-x/dsh-pet-indesktop/releases) 页面实际上传的文件为准。当前推荐下载的 Windows 产物如下：

| 版本 | 安装包（setup.exe） | 绿色版（zip） | 适合场景 |
|---|---|---|---|
| Chat WebM | `dsh-pet-standalone-setup.exe` | `dsh-pet-standalone-portable.zip` | WebM 高清播放 + AI 对话，功能完整 |

选择建议：

- **想体验完整功能（含 AI 对话）**：装 Chat 版。
- **不想安装、追求便携**：用绿色版 zip，解压到任意目录双击即用。

> 2026-12-18 起三端只发布 Chat 版（`webm-chat`）：无 Chat 版已删除，不再构建或发布。
>
> **macOS（Apple Silicon）**：产物为 `dsh-pet-standalone-webm-chat-macos-arm64.zip`（onedir .app），随 [Releases](https://github.com/PangBai-x/dsh-pet-indesktop/releases) 一同发布，从该页面下载即可；首次打开步骤见下文「macOS（Apple Silicon）」。
>
> **上游历史版本**：分叉点之前（上游 v4.4.0 及更早，含 v4.3.x 整条发布线）的正式发布在本项目**不提供**，需要旧版时去上游 [`MerZlin/dsh-pet-indesktop` Releases](https://github.com/MerZlin/dsh-pet-indesktop/releases) 取。
>
> **Linux（x86_64）**：产物为 `dsh-pet-standalone-*-linux-x86_64.zip`（onedir 目录，解压即用），同样随 Releases 发布，见下文「Linux（x86_64）」。
>
> **GIF 变体**（旧版那个约 800 MB 的超大单文件，运行时会在 C 盘临时目录解压并可能残留缓存）自 v4.0.0 起不再默认发布；确有需要可按 [`docs/ONEDIR_PACKAGING.md`](docs/ONEDIR_PACKAGING.md) 的说明自行构建。

## 安装、升级与卸载

Android 原生悬浮桌宠已提供本地测试版构建入口，支持 Android 8.0 及以上。
安装、功能边界和构建步骤见 [Android 说明](docs/ANDROID.md)，实际验证范围见
[Android 交付报告](docs/PR-REPORT-ANDROID-PET-2026-10-15.md)。测试 APK 不作为正式发布附件。

### Windows：安装包（setup.exe）

1. **下载**：选择 `dsh-pet-standalone-setup.exe` 放到任意位置。
2. **双击运行**：如果出现 Windows SmartScreen 提示，点「更多信息 → 仍要运行」（软件尚未购买代码签名证书）。
3. **选择语言**：向导默认简体中文，也可切换 English，点「下一步」。
4. **选择安装目录**：
   - 默认目录为 `%LOCALAPPDATA%\Programs\dsh-pet-standalone`（当前用户目录，**不需要管理员权限**）；
   - 想装到其他盘符（如 `D:\`、`E:\`），点「浏览」自己选一个目录即可。
5. **附加任务**：可勾选「创建桌面快捷方式」（默认不勾选）。
6. **完成**：勾选「运行 dsh-pet-standalone」会立即启动桌宠。
7. **首次启动**：桌宠出现在屏幕右下角；系统托盘出现常驻图标（右键托盘可打开菜单）。

**常见问题**

- **找不到桌宠了？** 看系统托盘（可能收在「显示隐藏的图标」里），双击托盘图标可显示/隐藏桌宠。
- **想开机自启？** 右键托盘 → 勾选「开机自启」即可（写入当前用户注册表 Run 键，无需管理员）；也可以在「桌宠设置」中开启。
  - **自启不生效怎么办**：① 安全软件/系统优化工具（360、电脑管家、Defender 等）可能拦截或清理未签名程序的自启项——请到其"开机加速/启动项管理"中恢复；② 程序每次启动会自检：若发现"之前开启过但已被清理"，桌宠会气泡提醒；③ macOS 新版系统需在「系统设置 → 通用 → 登录项」中允许桌宠（勾选时也有气泡提示）。

### Windows：绿色版（zip 免安装）

1. 下载 `dsh-pet-standalone-portable.zip`。
2. 解压到任意可写目录（例如 `E:\dsh-pet\`），**保持文件夹内结构完整**。
3. 双击文件夹里的 `dsh-pet-standalone.exe` 即可运行。
4. 删除整个文件夹即完成卸载，不残留任何运行缓存。

> 绿色版与安装版是同一套 onedir 产物，运行行为完全一致；区别只是安装版多了快捷方式与卸载器。

### macOS（Apple Silicon）

1. **获取**：到 [Releases](https://github.com/PangBai-x/dsh-pet-indesktop/releases) 页面，在对应版本的 Assets 里下载 `dsh-pet-standalone-webm-chat-macos-arm64.zip`。若你手上的版本没有附 macOS 产物，请到 [Issues](https://github.com/PangBai-x/dsh-pet-indesktop/issues) 反馈——**不要自己去 Actions 页面点构建**，那是维护者发布流程的一部分。
2. **解压**：得到 `dsh-pet-standalone-webm-chat.app`，可拖入「应用程序」文件夹。
3. **首次打开**：应用未签名（ad-hoc codesign），Gatekeeper 会拦截——**右键 .app → 打开**，或终端执行：
   ```bash
   xattr -dr com.apple.quarantine dsh-pet-standalone-webm-chat.app
   ```
4. **数据目录**：`~/Library/Application Support/whale-pet-standalone-<变体>/`（各变体相互独立，与 Windows 行为一致）。
5. **开机自启**：托盘/右键菜单勾选「开机自启」（按变体生成独立 LaunchAgent）。
6. **启动 DeepSeek Harness**：右键菜单的 **DeepSeek Harness** 子菜单与托盘菜单的两个启动项都提供「启动 dsh web 界面 / 启动桌面端界面」（**桌面端当前仅 Windows 支持**，macOS 上点它只会如实提示不支持，不会静默改开网页）。需安装 Node.js（`brew install node`）；启动器会自动探测 Homebrew/nvm 等路径并回退 `npx @deepseek-ai/dsh`。
7. **关闭 Dock 图标**：在「桌宠设置 → 常规 → 显示 Dock 图标」取消勾选后，Dock 隐藏会彻底生效——隐藏桌宠也不会把 Dock 图标临时唤回；恢复入口是菜单栏托盘图标（显示 / 隐藏、鼠标穿透、桌宠设置）。开启鼠标穿透或关闭 Dock 图标时，桌宠会气泡提示恢复位置。

> Intel Mac：当前 CI 只构建 arm64；Intel 用户请从源码运行（见下），或在 Intel 机器上自行构建。

### Linux（x86_64）

1. **获取**：到 [Releases](https://github.com/PangBai-x/dsh-pet-indesktop/releases) 页面，在对应版本的 Assets 里下载 `dsh-pet-standalone-webm-chat-linux-x86_64.zip`。若你手上的版本没有附 Linux 产物，请到 [Issues](https://github.com/PangBai-x/dsh-pet-indesktop/issues) 反馈——**不要自己去 Actions 页面点构建**，那是维护者发布流程的一部分。
2. **解压**：得到 `dsh-pet-standalone-webm-chat/` 目录，运行其中的同名二进制：
   ```bash
   unzip dsh-pet-standalone-webm-chat-linux-x86_64.zip
   cd dsh-pet-standalone-webm-chat
   chmod +x dsh-pet-standalone-webm-chat   # 一般无需，zip 已保留可执行权限
   ./dsh-pet-standalone-webm-chat
   ```
3. **首次运行缺库**（PySide6 需要少量系统库，常见发行版需安装）：
   ```bash
   # Debian / Ubuntu / Mint 等（其他发行版请找对应包名）
   sudo apt install libxcb-cursor0 libxkbcommon-x11-0 libegl1 libgl1 \
                    libfontconfig1 libdbus-1-3 fonts-noto-cjk
   ```
   - `fonts-noto-cjk` 用于中文显示（缺失时气泡/聊天中文会显示为方块）。
   - 默认按 X11 运行；Wayland 会话下若透明/置顶异常，可试 `QT_QPA_PLATFORM=xcb ./dsh-pet-standalone-webm-chat`。
4. **数据目录**：`~/.config/whale-pet-standalone-<变体>/`（各变体相互独立，与 Windows/macOS 行为一致）。
5. **开机自启**：托盘/右键菜单勾选「开机自启」（写入 `~/.config/autostart/` 的 .desktop 文件）。
6. **点击音效**：自动使用系统 `paplay`（PulseAudio）或 `aplay`（ALSA）；两者都没有时静默跳过。
7. **启动 DeepSeek Harness**：右键菜单的 **DeepSeek Harness** 子菜单与托盘菜单的两个启动项都提供「启动 dsh web 界面 / 启动桌面端界面」（**桌面端当前仅 Windows 支持**，Linux 上点它只会如实提示不支持）。需安装 Node.js；启动器会自动探测 PATH 并回退 `npx @deepseek-ai/dsh`。

> 建议在 X11 桌面（GNOME/KDE/Xfce 等）上使用；托盘图标依赖桌面环境的系统托盘支持（GNOME 需安装 AppIndicator 扩展）。

### 从源码运行（开发者）

需要 Python 3.10 或更高版本（CI 使用 Python 3.11，Windows 实机开发验证覆盖 Python 3.13）。在项目根目录执行：

```powershell
python -m venv .venv
.\.venv\Scripts\Activate.ps1
python -m pip install -r requirements.txt
python -m pet        # Windows 也可直接双击 run.bat（实际执行 pythonw -m pet）
```

源码入口默认包含 Chat 能力；可在本地配置中关闭聊天。完整的环境准备、依赖清单、运行期目录与常用命令见 [`docs/DEV-HANDOVER.md`](docs/DEV-HANDOVER.md) §1.2 与附录 A。

### 升级

- **安装版**：直接运行新版 setup.exe 覆盖安装即可，配置与聊天会话不受影响。
- **绿色版**：用新版 zip 解压覆盖旧文件夹即可。
- **从 v4.2.x 及更早升到 v4.3.0 及以后，先看升级说明**：[`docs/RELEASE-v4.3.0.md`](docs/RELEASE-v4.3.0.md) 的「升级说明」一节列了会改变观感的行为变更与旧配置键退役情况，其中常被问到的是——旧版右键菜单整体退役（原选旧版的用户自动切到新菜单，功能为旧版超集）；「直播捕获兼容模式」改为**重启级开关**，勾选重启后多只桌宠会先收拢为主宠（活跃清单保留，取消勾选再重启即回来）；**免打扰模式期间语音也一并静音**（丢弃不补播）；Agent 联动与主动识屏各删掉一族旧配置键，老存档里的这些值不再被读取。逐条处置见该文档，本页不重复。
- **升级不会丢数据**：设置与聊天会话在**按变体独立**的数据目录里（见 [数据目录](#数据目录)），覆盖安装/解压不影响它们。
- **升级前建议先备份整个数据目录**：数据目录按**变体**分、**不按版本分**——同一变体的新旧版本共用同一个目录，升级会就地改写里面的配置。把整个目录复制一份，是回退时唯一可靠的凭据。
- **回退前先核对迁移备份**：从 v4.2.x 及更早升到 v4.3.0 及以后时，程序会把主宠的每宠设置（位置、尺寸、角色、音效、气泡等）从 `config.json` 迁进 `config-slot-0.json`，并清掉 `config.json` 里的这些键（迁移前留了一份 `config.json.pre-slot0-migration.bak`）。**旧版本不读 `config-slot-0.json`**：升上去之后直接把产物换回 v4.2.x，主宠会回到默认位置与尺寸。要在 4.3 前后来回切，先退出桌宠，再用上面那份目录备份（或 `config.json.pre-slot0-migration.bak`）恢复数据目录，而不是只换 exe。

### 卸载

- **安装版**：`设置 → 应用 → 已安装的应用`（或「控制面板 → 程序和功能」）→ 找到 `dsh-pet-standalone` → 卸载。
- 卸载程序会删除安装目录与快捷方式；各变体的数据目录（见下方「数据目录」）中的配置与会话默认保留，如需彻底清除可手动删除对应目录。

### 数据目录

设置与聊天会话保存在**按变体独立**的数据目录里（重装不会丢失；同一变体的新旧版本**共用**同一个目录，不是按版本隔离——升级会就地改写它，升级前请先备份）：

| 系统 | 数据目录 |
|---|---|
| Windows | `%APPDATA%/whale-pet-standalone-<变体>/`（源码运行为 `%APPDATA%/dsh-pet-standalone/`） |
| macOS | `~/Library/Application Support/whale-pet-standalone-<变体>/`（源码运行为 `~/Library/Application Support/dsh-pet-standalone/`） |
| Linux | `~/.config/whale-pet-standalone-<变体>/`（源码运行为 `~/.config/dsh-pet-standalone/`） |

目录名按变体分：打包版 `whale-pet-standalone-webm-chat`、源码运行为 `dsh-pet-standalone`（与上游 `dsh-pet-standalone-*` 完全分开，互不抢锁）。目录中主要包含：

```text
config.json                      # 全局设置；v4.3.0 起主宠的每宠键迁到 config-slot-0.json
config-slot-0.json               # 主宠的每宠设置（多宠时另有 config-slot-N.json）
config-slot-N.json               # 其它桌宠各自的设置
config.json.pre-slot0-migration.bak   # 上述迁移前的 config.json 备份（只在做过迁移的目录里）
sessions/<character_id>/<session_id>.json      # 主宠会话；其它桌宠为 sessions-slot-N/
pet.log
```

配置格式当前为 **v4**（`config.json` 的 `version` 字段；每宠档案 `config-slot-N.json` 同版），并兼容历史平铺字段，例如 `chat_api_url`、`chat_api_key`、`chat_model`、`chat_system_prompt` 和 `chat_enabled`。

### 旧版 onefile 缓存清理（仅旧版本需要）

旧版单文件 EXE（onefile）运行时会在系统临时目录创建 `_MEI数字` 目录，崩溃或强制结束时可能残留；**当前 onedir 发布版不会再产生该缓存**。程序启动时仍会自动尝试清理超过 24 小时的遗留目录，并跳过当前进程正在使用的运行目录；权限不足或目录被占用时只记录日志，不强制修改 ACL。

也可以使用项目提供的专用脚本检查：脚本默认只预览，不会删除任何目录。确认所有桌宠进程都已退出后，才使用 `--delete`：

```powershell
python scripts/cleanup_mei_cache.py
python scripts/cleanup_mei_cache.py --min-age-hours 0
python scripts/cleanup_mei_cache.py --delete
```

如果某些目录因权限异常仍无法删除，请先退出所有桌宠，再用管理员 PowerShell 运行脚本；脚本不会自动接管目录所有权，避免误操作其他临时文件。

## 快速开始

1. 桌宠默认出现在屏幕右下角，播放待机动画。
2. 右键桌宠打开菜单；**左键点击**触发互动动画，**按住拖动**可移动桌宠。
3. 首次使用建议打开「设置」：右键桌宠 → 桌宠设置（或托盘菜单 → 桌宠设置）。改完点左下角**「保存并退出」**才会写盘并立即生效；直接关窗（X / Esc）不保存、本次改动丢弃。少数几项要重启或重新登录才生效，清单见[新版设置对话框](#新版设置对话框)。
4. 让它说话：设置 → 互动 →「自言自语」（定时气泡）与「点击与音效」（点击反馈、点击台词朗读）都在这里；点击、拖动、丢出去、拖文件给它都有不同反应。
5. 单宠：右键菜单不再提供「生小肥鱼」多开入口（D51）；已存在的子宠配置仍可读，主宠可随时恢复。
6. 提供「AI 对话」（右键菜单）与「AI 设置」（**托盘菜单**，打开的是设置窗的「AI 与对话」页）入口。AI 对话的零基础配置见 [AI 对话使用教程（Chat 版）](#ai-对话使用教程chat-版)。

## 功能概览

### 桌宠窗口

- PySide6 透明、无边框、置顶窗口（无边框圆角窗口，窗外无方形背景）。
- 支持点击互动、拖动、拖动惯性、方向转向和系统托盘。
- **锁定位置**：设置开启后桌宠不可拖动（点击互动仍有效）。
- **SHIFT+左键拖动**：设置开启后必须按住 SHIFT 才能拖动桌宠。
- **不透明度**：桌宠窗口透明度 10%–100% 可调，保存立即生效。
- 支持角色切换；角色目录按素材自动发现，不要求把角色写死在代码中。
- 右键菜单使用**新版现代菜单**（紧凑分组 + 线性图标 + 半透明表面），可跟随系统/浅色/深色主题，UI 字体/字号/密度/圆角/浅深主题色均可调，内容与层级可在设置里编排。旧版经典菜单已**全量移除**（2026-10-08），不再有菜单版本切换项；原选旧版的用户自动使用新版菜单，功能为旧版超集。
- 新版菜单首行彩蛋入口（欧鲸鲸，可配置头像/标题/图片目录）可配置（「快捷启动」与「生小肥鱼」已按 D51 退役）。
- 右键菜单提供 **DeepSeek Harness** 子菜单（启动并打开页面 / 重启服务 / 停止服务），托盘菜单是两个平铺启动项（启动 dsh web 界面 / 启动桌面端界面）：
  - **「启动 dsh web 界面」**：一键后台拉起 `dsh web` 并自动打开浏览器（默认端口 38080，可用环境变量 `DSH_PORT` 覆盖）。启动命令自动适配不同安装方式（PATH 上的 `dsh` → node 全局包 → 官方 `npx @deepseek-ai/dsh`），macOS 同样可用（需装有 Node.js）。若本机已有 dsh web 在运行（含官方默认端口），直接复用并打开现有实例，不再重复拉起。
  - 首次运行时 npx 拉取组件 + dsh 自举（可能出现 npm/pnpm 安装窗口）在网络较慢时需要几分钟属正常现象，桌宠会冒泡提示启动中；想跳过首次下载可提前手动 `npm install -g @deepseek-ai/dsh`。
  - **「启动桌面端界面」**打开已安装的 **DeepSeek Harness 桌面端**（当前仅 Windows 支持）：常见安装位与注册表卸载项都会探测，已安装就直接打开，未安装会如实报错、不会悄悄改开网页；桌面端是你自己的应用，桌宠退出**不会**关掉它。
  - **「重启/停止服务」带确认框**（列出将终止的 PID 与端口）：`--no-open` 静默常驻之后没有可关闭的控制台窗口，这两个入口就是关掉它的正规方式——不必再去任务管理器杀进程。停止前会核验目标是 dsh web，端口被别的程序占用时**只报告、不终止**（避免误杀）；macOS 上暂不支持反查（会如实报告「读不到持有它的进程」）。退出桌宠**不会**顺带停止你自己起的 dsh 服务（桌宠自拉起的那份由退出收口负责收掉）。
- 托盘菜单（鼠标穿透 / 开机自启）勾选状态与设置实时同步。

### 新版设置对话框

- 侧边栏 + 卡片式布局，按能力域分 10 页：常规 / 桌宠 / 互动 / 菜单 / 功能 / AI 与对话 / 自动化与联动 / 语音 / 文件识别 / 更新。「桌宠」「互动」「菜单」等域内再用页内标签切「显示与音乐 / 动作与碰撞」这类同级任务；搜索命中另一标签的行会自动切过去。
- **只有「保存并退出」才保存**：点左下角保存按钮写入设置并刷新桌宠；直接点 X、按 ESC 是**放弃本次改动**（不写盘、不弹框），改到一半不想留就关窗走人。
- **两个例外**（点「保存并退出」照常写入，但当前进程不按新值跑，行内也写着同一句）：`允许桌宠跨屏` 和 `直播捕获兼容` 要**重启**后生效。
- **Ctrl+F 直接搜**：设置窗任意位置按 **Ctrl+F**，光标进侧栏搜索框并全选；回车 / ↓ 前进、↑ 后退（第一条上按 ↑ 回绕到最后一条），命中会切到对应页、展开折叠并高亮。搜索是**跳转式**不是过滤式，不会把人困在空列表里；侧栏的「恢复默认设置 / 保存并退出」是命令、不在搜索范围内。
- 深色系统下全界面可读：自绘开关、下拉、选项弹窗、颜色块均适配明暗主题。
- 彩蛋入口、菜单外观（颜色/圆角/半透明/字体）、点击音效等集中管理。
- 桌宠显示分组可调「气泡文字大小」（50–300%，默认 100）：气泡列宽/换行预算/label 尺寸与字号用**同一个系数**等比放大；默认 100% 时与旧版逐像素一致。审批/提问气泡为固定布局，不随本项变化。

### 动画播放

- WebM 版：直接播放透明 WebM，默认素材为 640×360、24fps。
- 播放速率可在设置中调整，可选 `0.5x` / `0.75x` / `1.0x` / `1.25x` / `1.5x` / `2.0x` / `3.0x` / `4.0x`（默认 `1.0x`）。
- 动画按 `idle`、`turn`、`move`、`click`、`drag`、`random` 等目录组织。
- 支持相邻非待机动画之间的等待间隔；等待期间只播放待机和转向动画。
- 支持随机自言自语气泡；没有自定义文本时使用内置文本。
- 素材懒加载 + 优先级预热：冷启动更快；**桌宠隐藏后暂停动画解码与活动定时器（隐藏时 CPU 接近 0），显示时立即恢复**。

### AI 对话（Chat 版）

- **新版双栏工作台**：左侧会话导航（搜索/重命名/置顶/批量管理）+ 右侧消息画布；**经典手机式窗口**保留可切换。
- 支持 OpenAI Chat Completions 兼容接口；自定义 API 地址、模型、超时、温度和最大输出 token。
- 支持 SSE 流式输出、多轮上下文裁剪、会话 JSON 持久化、停止生成、失败重试。
- 消息支持 **Markdown 渲染**（表格、代码块、列表），复制按钮复制原文；模型输出的原始 HTML 按字面显示、不渲染。**现代双栏工作台自 v4.3.0 起支持**；经典手机式窗口与快捷气泡（快捷提问 / 灵动岛问答）的 Markdown 自 v4.3.1 起支持，三处渲染口径一致。
- 会话按角色隔离；切换角色时不会把旧角色消息带入新角色。
- 聊天窗靠近桌宠显示，并支持选择是否跟随桌宠移动；背景支持内置主题壁纸 / 自定义图片 / 裁剪取景。
- API Key 优先使用系统钥匙串；钥匙串不可用时可按设置选择配置文件回退。
- AI 对话窗口是**独立窗口**：不改变桌宠主窗口的透明背景、mask、鼠标穿透与动画状态机。

### 主动识屏陪伴（Windows + Chat 版，默认关闭）

- 白名单应用切换时以桌宠口吻冒泡关怀（截图 + 前台窗口上下文 → 视觉模型）。
- 停留时长门限、闲置判定、冷却间隔、每日上限、免费模型优先、dry-run 验证模式。
- 截图仅在内存中压缩处理并直接发送给视觉模型，不写入本地文件、不保留副本。

### Agent 联动（默认关闭）

- 内置 DSH 桥接插件（`integrations/dsh-pet-bridge`）与 Claude hooks 安装器：感知 AI Agent 状态并切换动作，支持开始干活、过程汇报、任务完成三种气泡反馈，右键 Agent 联动子菜单可独立开关。
- **DSH 富事件状态**：thinking（思考）/ working（干活，带工具名）/ attention（需确认）/ error / idle 多态呈现，多会话按 attention > error > working > thinking > idle 聚合，子代理不抢状态；审批与提问为**纯提示常驻气泡**（引导回 DSH 界面处理），同一 Agent 的并发审批/提问按 `interaction_id` 互不覆盖。
- **开机即按配置装配**：重启后已开启的 Agent 联动与主动识屏直接生效，不再需要手动展开一次菜单或开关一次设置对话框。
- **自定义联动 Agent**：在 `config.json` 的 `agent_link.custom_agents` 里声明任意 Agent（key / 显示名 / 事件文件路径），桌宠即对其 JSONL 事件文件做只读监听，联动行为与内置 Agent 一致——不改代码即可接入任何能写本地文件的 Agent，协议详见 [`docs/AGENT_LINK_PROTOCOL.md`](docs/AGENT_LINK_PROTOCOL.md)。
- **一键启动 DSH**：本机已在跑 dsh web（含官方 3080）时直接复用，不再拉起第二个实例；Windows 上 node/pnpm 解析覆盖 nvm-windows/nvm/fnm/Volta/scoop 等布局，也可用 `pnpm_bin` 配置键手动指定 pnpm 入口。

### 看看屏幕（Chat 版）

- 右键菜单 →「看看屏幕」：截取当前屏幕（含多显示器）→ 附带前台窗口「程序名 | 标题」上下文 → 发给视觉模型，用人设口吻回应一句（关心/吐槽/好奇），结果以气泡显示。
- **回复会自动同步到 AI 对话当前会话**（一条 `[看看屏幕] 前台窗口：…` 记录 + 一条回复），可继续追问；聊天窗未打开时仅气泡显示、不写入。
- 截图自动压缩（最长边 768px、JPEG 70）后仅在内存中处理并直接发送到你配置的模型服务商，不写入本地截图文件、不保留副本；不发送到本项目自建服务器，请你遵循所配置模型服务商的隐私政策。
- 视觉模型在「设置 → AI 与对话 → 视觉能力」里配置：可手填模型名/独立端点/独立密钥，或勾选「同聊天模型」复用聊天配置；DeepSeek 聊天模型会自动映射到预览版视觉模型。
- **注意：每次「看看屏幕」都会按一次视觉模型请求计费，消耗对应模型的 token**（截图按像素折算 + 回复输出）；有 4 秒冷却防连点，免费档高峰可能遇到限流（稍后重试即可）。

### DeepSeek 余额（Chat 版）

- 右键菜单或托盘 →「DeepSeek 余额」：查询 DeepSeek 开放平台账户余额，以气泡显示（如"余额 ¥12.34（充值 ¥10.00 / 赠送 ¥2.34）"）。
- 数据来自 DeepSeek 官方 `/user/balance` 接口，使用当前配置的 API Key 鉴权（需使用 DeepSeek 官方端点）；查询结果 30 秒内缓存复用，重复查询秒回。
- 桌宠设置可开启「余额自动刷新」（分钟级，0=关闭），到点自动查询并气泡显示；也可开启「点击显示余额」（与点击自言自语自动排队）。
- 实现参考 [MeteorNOX/DeepSeek-Balance-Whale-Widget](https://github.com/MeteorNOX/DeepSeek-Balance-Whale-Widget)（见 [项目来源与素材声明](#项目来源与素材声明)）。

### 点击音效

- 点击桌宠触发 Q 弹时播放短促音效（内置合成音，可在桌宠设置中关闭）。
- 可自定义声音：把 `click.wav` 放到桌宠数据目录 `sounds/` 下即可替换内置音效。

### 全局快捷键（设置 → 互动 → 快捷键，默认不绑）

> v4.3.4 新增：三个动作各录一个**系统级**组合键，在别的程序前台时也生效。

- 三个动作：**AI 对话**、**看看屏幕**、**截图提问**（与右键菜单同一条入口）。
- **默认全空**，一个键都不绑；右键菜单照常可用。
- **必须带修饰键（Ctrl / Alt / Shift / Win 之一）**：单独一个键会抢走打字输入，所以录入时会被
  清空（鼠标停在录入框上有说明）。右边的「清除」回到不绑。
- **被别的程序占用时那条不生效**：Windows 的热键表是独占的，日志里能查到失败记录。
  设置页是独立进程、拿不到注册结果，所以它在行内提前写清后果，不会假装「已生效」。
- **只有 Windows 注册**：其它平台能看能存，但不生效，行内会写明。
- 改完点「保存并退出」即生效，**不用重启**。

### 音乐播放器入口与路径（Windows）

> 本段描述的这批改动（右键菜单补两个入口、设置页给四个播放器建行）**自 v4.3.1 起提供**（#285）。

- 右键菜单「音乐」按播放器逐个给出「打开〈播放器〉给主人放歌」入口：**网易云音乐、QQ音乐、酷狗音乐、汽水音乐**（后两个是本次补上的，此前只有前两条）。
- 桌宠先自己找：按每个播放器登记的常见安装目录名搜几个盘符与用户目录（最多三层，含安装器把程序放进「版本号子目录」的情况；不联网、不做全盘扫描），找不到的条目在菜单里**置灰并写明原因**，不会点了没反应。
- 找不到或装在别处时，在「桌宠设置 → 桌宠 → 显示与音乐 → 播放器路径（高级）」里给四个播放器各填一个可执行文件路径（`…\KuGou.exe` 这类程序本体，不是快捷方式）。也可以点「自动检测」让桌宠自己找一遍：**每点一次都会重新搜**（上次没找到的也会再找），找到就填进上面四行、**覆盖那里原有的内容**；检测期间你自己改过的行会保留、不会被覆盖（结果弹窗里会说明）。本次没扫完的行显示**「未完成」**（可以稍后再点一次），不会说成「没找到」。搜索在后台跑，不会卡住设置页。手填的路径**以它为准**：文件不存在时菜单如实提示找不到，不会偷偷回退自动搜索（避免"看起来能用、其实用的不是这个"）。
- **这些路径只影响右键菜单的「打开…给主人放歌」，与歌词无关**：路径留空、填错、填成另一个播放器，都不会让歌词显示或消失。歌词取自**系统媒体会话**（系统当前正在播的那首歌），需要播放器把播放信息交给系统——酷狗要在它自己的设置里打开「支持系统播放控件」。所以**歌词不显示时改这里的路径没有用**：先确认播放器有没有把正在播的信息交给系统。

### 待办提醒

- 右键菜单 →「待办」面板增删改（带矢量图标），数据按实例落盘（`todo_items[-instance].json`，原子写）。
- 到期提醒 + 提前提醒（`todo_reminder_lead_minutes`，默认提前 5 分钟）、10 分钟宽限；一次性待办到期自动归档；错过宽限的提醒静默盖戳，不会一次轰炸。
- 提醒形式：桌宠可见时用气泡，否则走桌面通知（由 `system_notifications_enabled` 总门控，默认开）；总开关与提前量在「设置 → 自动化与联动 → 待办提醒」。

### 边缘交互与彩蛋玩法

- **黄金回旋**：右键菜单新增「黄金回旋」入口；「设置 → 互动 → 点击与音效 → 点击反馈」可开「点击触发黄金回旋」（点击动画播完自动接回旋）与「点击回旋跳过动画」（点击直接回旋、跳过 Q 弹/点击素材）；连点逐圈加速（700ms → ×0.82 → 200ms 下限）。
- **边缘探头**（`edge_probe_enabled`，默认关）：拖到屏幕左右边缘自动进入 ±45° 探头姿态（常驻露出 0.55、点击拉直 0.82、数秒自动退回）；探头激活时点击不播点击音效，**且移动被闸门拦住**（不会被平移出屏幕边缘）。
- **撞飞彩蛋**：探头激活状态被撞飞时头部跟随速度方向整帧旋转，低速触碰边界/其它桌宠回正，落地停稳 5 秒后重新吸附。
- **拖文件模拟吃掉**：把文件拖到桌宠身上播放吃动画并记录统计（**不真实删除文件**）。

### 右键菜单编排（可配置菜单）

- 「设置 → 菜单」左侧编辑、右侧**实时预览**：显隐勾选、移动到子菜单/根、新建子菜单、插入/删除分割线、别名（运行时只显别名）、图标覆盖（内置矢量 / none / 本地图片 ≤5MB，contain/cover）、恢复默认名称/图标/布局、删除子菜单（二次确认，子项提升回根）。
- 配置缺失回默认模板；损坏/不支持的 schema 只保留「桌宠设置 / 退出」安全菜单；旧自定义树自动补入新默认项；动作缺条件置灰 + tooltip。
- 同页 Tab 还有「快捷启动」（双行应用列表编辑，无配置时子菜单显示禁用占位「尚未配置快捷项」）与「外观」（主题即时生效、开关从属项「开显关隐」）。

### 省电模式

- 在「设置 → 桌宠 → 动作与碰撞 → 动画与移动」开启「省电模式」后：**停止后台动画预热**（不再预载非核心动画的首帧），降低待机时的 CPU 与内存占用。
- **默认（合成窗）拓扑下它不降帧**：闲置时的系统降载自动进行，画面帧率由素材自己驱动，与本开关无关。只有 **legacy 单窗路径**（勾选「直播捕获兼容模式」重启后，或开发者用的 `PET_RENDER_TOPOLOGY=legacy`）才按半帧率呈现（24fps 素材 → 12fps 效果），任何交互立即恢复全帧率。
- 默认关闭；这是**全局**一项（写在主配置里，任意桌宠的设置页都能改）。

### 性能与内存治理

- **多宠共用一条解码链**：多只桌宠是同一进程内的多窗，同角色多窗共用一条进程内解码链（不再是每只一个解码进程），长时运行内存稳定、不再单调上涨；隐藏后暂停动画解码与活动定时器（隐藏时 CPU 接近 0）。机制与平台无关，且没有开关。
- 其余项（首帧缓存预算、启动与内存降载、频闪根因等）与**各轮的实测数字、口径**（命令 + 环境 + 样本量）见 [`docs/DEV-HANDOVER.md`](docs/DEV-HANDOVER.md) §10.2 与 [`docs/INDEX.md`](docs/INDEX.md) 的 PR 报告存档（PR #76、内存专项）。

### 单进程多开与共享解码

- **多宠恒为进程内多开**：点「生小肥鱼」在**同一进程**内孵化新桌宠（独立 slot / 配置 / 会话 / 素材库），空闲时多只播的是同一份待机素材，由进程内帧扇出（`DecodeFanoutHub`）统一解码——待机时 ffmpeg 解码进程从 N 个减到 1 个，解码 CPU 与内存显著降低；机制与平台无关。历史上那个「单进程多开（省内存）」开关已随拓扑收口退役，现在没有开关也没有多进程多宠形态（捕获模式 / `PET_RENDER_TOPOLOGY=legacy` 下的单窗 PetWindow 只渲染主宠）。
- 每只桌宠的设置存档（含位置、角色、气泡等每宠项）各自独立，不会丢配置。
- 失败无感回退：无发布者、断流等任何情况下，消费端都会自动回退本地解码，播放行为与关闭时一致。

**多宠下的设置作用域**（单合成窗多宠一共三档，设置页按档标注）：

- **每宠档案**（右键某只 → 桌宠设置，改哪只影响哪只）：角色与缩放、播放速率、拖动物理 / 静止放手下落 / 抛掷力度、点击音效与碰撞音效（开关 / 音量 / 音源包）、气泡与自言自语（开关 / 台词 / 间隔 / 时长 / 配图 / 气泡方案 / 文字大小）、点击触发自言自语与点击朗读、点击显示余额、这只自己的碰撞开关、位置与朝向、各自的聊天会话。这些存在这只宠自己的档案 `config-slot-N.json` 里（主宠是 `config-slot-0.json`）；**主宠设置页改的也只是主宠自己那份**。
- **整窗**（一窗多宠里只有一份窗旗标、一个窗口透明度，物理上按整窗生效；子宠页这些行会标注「对所有桌宠生效」）：窗口置顶、鼠标穿透、光标隐藏时自动穿透、全屏时自动隐藏、不透明度、锁定位置、SHIFT+左键拖动。
- **全局**（进程与整个产品一份，写在主 `config.json`）：托盘、更新检查、待办提醒、共享解码链、Agent 联动与主动识屏（dsh 等 agent 只有一条连接，全部窗共享状态）、菜单编排与外观、开机自启、省电模式、直播捕获兼容（重启级）、首帧缓存预算。
- 注意：**全局项在任意一只桌宠的设置页上都能改**（行内会写明「影响所有桌宠」），不再有「只有主桌宠能改」的置灰项；侧栏的重置也是两个动作——「重置本宠设置…」只重置这只宠的档案（保留位置），「重置全局设置…」只重置全局那一份。

### 内存调节（高级，改 config.json）

以下键暂无设置 UI，编辑数据目录下的 `config.json` 后重启生效：

| 键 | 默认 | 说明 |
|---|---|---|
| `first_frame_cache_max_mb` | 8 | 首帧缓存总预算（MB，4-64）。多开时按进程共享一份预算 |
| `predict_prewarm_lead_ms` | 350 | 预测式预热：动画播到结尾前提前多少毫秒预解码预测的下一段首帧（有效 200-600，越界自动夹到边界；没有「关闭」档，关后台预热请用省电模式） |
| `ffmpeg_recycle_minutes` | 10 | ffmpeg 解码子进程在圈边界的定期回收间隔（分钟，2-120）；0=不回收 |

## 使用教程

### 基本操作

| 操作 | 效果 |
|---|---|
| 左键点击桌宠 | 触发点击互动动画 |
| 按住并拖动 | 移动桌宠；松开后根据拖动方向和速度处理转向、移动或惯性。**多显示器**下可以拖到 / 丢到任意一块屏 |
| 按住 SHIFT + 左键拖动 | 开启了「SHIFT+左键拖动」时，这是唯一的拖动方式；未开启时 SHIFT 无特殊含义 |
| 右键桌宠 | 打开带图标的上下文菜单；可选择「生小肥鱼」启动独立的新桌宠，或在「桌宠控制」里改窗口能力 |
| 双击托盘图标 | 显示 / 隐藏桌宠 |
| 右键托盘图标 | 打开设置、AI 对话、开机自启、DeepSeek Harness（启动/重启/停止）、退出等菜单 |
| 拖拽桌宠时 | 若开启了聊天窗跟随，聊天窗口会一起移动；默认不跟随 |

### 锁定位置 / SHIFT 拖动 / 不透明度

在「桌宠设置 → 桌宠 → 动作与碰撞 → 拖拽与弹射」（锁定位置、SHIFT 拖动）与「桌宠设置 → 桌宠 → 显示与音乐 → 显示」（不透明度）中：

> 这三项在一窗多宠的单合成窗里是**整窗**作用域——只有一份窗旗标、一个窗口透明度，所以改了会影响这一窗里的所有桌宠（设置页会标注「对所有桌宠生效」）；逐只独立的是位置、尺寸这类每宠档案项。

- **锁定位置**：开启后桌宠固定不动，怎么拖都拖不走（点击互动仍然有效）；想再调整位置时关闭即可。
- **SHIFT+左键拖动**：开启后普通拖动被禁用，必须**按住 SHIFT 再左键拖**才能移动桌宠——适合防止误拖，或桌面有别的操作需要普通左键时使用。
- **不透明度**：10%–100%，数值越小桌宠越透明（半透明效果），保存立即生效。

> 三者与「鼠标穿透」的区别：锁定/SHIFT 只是禁止拖动，点击互动（点头、音效、彩蛋）照常；鼠标穿透是桌宠完全不接收鼠标事件（点击会落到下层窗口），需要从托盘菜单关闭（或到「桌宠设置 → 互动」里改）。开启「鼠标穿透」时桌宠会气泡提示恢复位置。

### 开机自启

1. 右键系统托盘图标。
2. 勾选菜单中的「开机自启」。
3. 取消勾选即关闭自启；状态直接读写当前用户的注册表 Run 键，无需管理员权限。

### 调整播放速率

1. 右键桌宠（或托盘菜单）→「桌宠设置」。
2. 调整「播放速率」。
3. 点击保存或应用。
4. 播放当前动画或切换到下一段动画，观察节奏是否变化。

速率对当前片段和后续片段均生效；可选 `0.5x` ~ `4.0x`（默认 `1.0x`）。

### 设置动作等待间隔

「动作等待间隔」用于降低连续动作过于密集时的节奏：

1. 在设置中找到「动作等待间隔」。
2. 输入间隔秒数，默认是 `0`。
3. 设为 `0`：保持当前连续播放行为。
4. 设为大于 `0`：相邻的非待机、非转向动画之间等待指定时间；等待期间仍允许待机和转向动画播放。

这个设置只影响动画调度，不会阻塞窗口拖动、点击、设置窗口或聊天窗口。

### 开启自言自语气泡

1. 在「桌宠设置」中勾选「开启自言自语气泡」。
2. 设置「随机间隔最短」和「随机间隔最长」。
3. 在「自言自语内容」中每行填写一条文本。
4. 留空会恢复内置内容，例如：

```text
好女孩……
好模型……
欧鲸鲸……
```

气泡默认显示在角色当前可见形象边界的正上方并水平居中；屏幕上方空间不足时，会自动选择不遮挡角色的候选位置。自言自语窗口不会改变桌宠的透明 mask，也不会阻止桌宠移动。

### 直播捕获兼容模式（Windows）

用哔哩哔哩直播姬 / OBS 做**窗口捕获**时，如果窗口列表里找不到桌宠，是因为桌宠默认是"工具窗口"形态（不占任务栏，捕获软件会过滤掉这类窗口）——这就是同类软件 Bongo Cat 能被捕获而桌宠不能的原因。

解决办法：打开「桌宠设置 → **常规** → **直播捕获（高级）**」（折叠组，默认收起，点开即见），勾选其中的**「直播捕获兼容」**（Windows），**保存后重启桌宠生效**：

- 重启后桌宠走单窗口渲染路径，变为普通顶层窗口并显示标题「dsh-pet 桌宠」，直播姬/OBS 的窗口捕获列表即可看到并选中它
- 重启时多只桌宠会先**收拢为主宠物**（小肥鱼暂不出现；清单保留，取消勾选再重启即回来）；该模式下「生小肥鱼」不可用（单窗口径），点击会提示「直播捕获兼容模式仅主宠物」
- 该开关按**重启**生效：撤销勾选也要重启才恢复原样（不让正在被捕获的窗口当场变回工具窗口）。它是**全局**项（写在主配置里），**任意一只桌宠的设置页都能改**，行内写明「影响所有桌宠」
- 自言自语与快速对话气泡也会临时变成桌宠主窗的**子内容**：捕获「dsh-pet 桌宠」这一个源即可同时看到桌宠和气泡，不需要为气泡另加窗口源
- 气泡在捕获模式下会在桌宠窗口范围内自动选位（上方空间不足时放侧面/下方），避免被主窗边界裁掉；关闭捕获模式后恢复原本的独立浮出定位
- 代价：任务栏会出现桌宠图标（不开直播时取消勾选即可恢复原样）
- 开启后窗口置顶、鼠标穿透等其余行为不受影响

**已知限制（如实说明）**：桌宠窗口是分层透明窗口（layered window），OBS 的
**「BitBlt」/「游戏捕获」模式读不到它的画面内容**——会得到黑屏，这是分层窗口的
技术限制，属预期行为，不是本功能没生效。请使用 **「Windows 10（1903 及更高版本）」
窗口捕获模式**（OBS 里叫「Windows 10 窗口捕获」，走 Windows Graphics Capture），
或直播姬的对应窗口捕获模式。让捕获源能拿到画面内容的进一步修复在 Phase B 跟踪，
本阶段只保证窗口可被枚举、可被选中。

### 切换角色

1. 打开右键菜单中的角色选择入口。
2. 选择角色后，桌宠会加载对应角色目录中的动画（菜单每次打开都会重新扫描，无需重启）。
3. Chat 版会同步更新聊天窗口的角色名称、头像回退、主题色、有效 system prompt 和会话列表。
4. 角色之间的消息历史相互隔离。

#### 热加载新角色：文件怎么放

除内置角色外，桌宠会自动扫描**外部角色目录**发现新角色。目录名即角色 ID，按下面的树状结构放置即可（目录里含 webm 或 gif 即被识别）：

```text
characters/                          ← 外部角色根目录（见下方两个扫描位置）
└── <新角色ID>/                      ← 目录名 = 菜单里显示的角色 ID，如 mycat
    ├── manifest.json                ← 可选：角色名 / prompt / 主题色 / 动作映射
    └── videos/
        ├── idle/                    ← 待机（可多个）
        │   └── 待机呼吸.webm
        ├── turn/                    ← 转向
        │   └── 东张西望.webm
        ├── move/                    ← 移动
        │   └── 原地踏步.webm
        ├── click/                   ← 点击回应
        │   └── 点击开心.webm
        ├── drag/                    ← 拖拽（可选）
        │   └── 悬空反馈.webm
        └── random/                  ← 随机动作池
            └── 吃零食.webm
```

**两个扫描位置**（exe 同目录优先，其次用户数据目录；用户数据目录跨安装/升级保留）：

| 平台 | exe 同目录 | 用户数据目录 |
|---|---|---|
| Windows | `<安装目录>\characters\` | `%APPDATA%\dsh-pet-standalone\characters\` |
| macOS | `.app/Contents/MacOS/characters/` | `~/Library/Application Support/dsh-pet-standalone/characters/` |
| Linux | 源码运行目录 `characters/` | `~/.config/dsh-pet-standalone/characters/` |

把新角色的 `videos` 放进去后，**右键桌宠重新打开菜单即可看到新角色**，选中即热加载——不需要重新打包或重启程序。透明 WebM 素材的制作方法见 [`docs/ASSET-PIPELINE.md`](docs/ASSET-PIPELINE.md)。

## AI 对话使用教程（Chat 版）

### 零基础快速配置（小白照抄版）

不想研究 API 的话，在「设置 → AI 与对话 → 模型与连接」里**只需要填一样东西：API Key**。其他按下面的值照抄即可：

| 设置项 | 填这个 |
|---|---|
| API 地址 | `https://api.deepseek.com` |
| 模型 | `deepseek-v4-flash` |
| API Key | 在 DeepSeek 开放平台创建（步骤见下） |

> 软件首次打开时，API 地址和模型**默认就已经是上面这两个值**（DeepSeek），不用改；只要把 API Key 粘进去就能用。

**如何创建 API Key（5 分钟搞定）：**

1. 打开 DeepSeek 开放平台：<https://platform.deepseek.com>
2. 用手机号注册 / 登录账号
3. 左侧菜单找到 **「API Keys」→「创建 API Key」**
4. 复制生成的 `sk-` 开头的密钥
5. 回到桌宠 → 右键 →「桌宠设置」→ 左侧「AI 与对话」→「模型与连接」→ 把密钥粘贴到 **API Key** 那一行 → 点侧栏底部的 **「保存并退出」**（AI 页上没有单独的存档按钮，存档按钮只有侧栏这一个）
6. 点 **「测试连接」**，看到「连接成功」就完成了，去聊天吧！

**小提示：**

- API Key 只在创建时完整显示**一次**，创建完记得立刻复制保存（丢了就重新建一个，旧的作废）。
- 新注册账号一般会赠送一点测试额度；用完后到开放平台的「充值」页面充值，充多少用多少。
- 如果显示「认证失败（401/403）」，基本就是 Key 复制漏了字符或多了空格，重新粘贴一次。
- 显示「余额不足（402）」就是没额度了，去平台充值即可（网络和配置都是好的）。

### 第一步：配置 API

1. 打开设置：右键桌宠 →「桌宠设置」（或托盘菜单 →「桌宠设置」）→ 左侧「AI 与对话」。**托盘菜单里的「AI 设置」**是这一页的直达入口（右键菜单里没有这一项）；从「AI 设置」进来同样落在这页上。填完点侧栏的「保存并退出」。
2. 新建或选择一个 Provider。
3. 填写兼容接口的 API 地址、模型、超时和生成参数。
4. 填写 API Key，并按提示选择钥匙串或配置文件回退。
5. 使用「连接测试」确认配置可用。

首期协议是 OpenAI Chat Completions 兼容协议。Gemini 等其他服务只有在提供兼容网关或兼容端点时才可使用。

### 常见错误码说明

AI 对话接口返回的常见 HTTP 状态码含义与处理方式（「测试连接」与聊天发送遇到 HTTP 错误时，软件内会显示状态码与原始错误信息）：

| 状态码 | 含义 | 处理方式 |
|---|---|---|
| 401 / 403 | API Key 无效或无权限 | 检查「AI 与对话」页里「模型与连接」的 API Key 是否正确、是否过期，或服务商账号权限是否足够 |
| 402 | 账户余额不足（Insufficient Balance） | 到服务商开放平台充值后重试；此错误说明网络与证书均正常，请求已到达服务器 |
| 429 | 请求过于频繁（限流） | 稍等片刻后重试；也可降低对话频率或减少会话历史长度 |
| 5xx | 服务端故障 | 服务商临时问题，稍后重试 |
| 网络连接失败 / 超时 | 无法连接 API 地址 | 检查网络与代理；确认地址可达、超时值足够 |
| SSL CERTIFICATE_VERIFY_FAILED | 证书校验失败 | 开着代理/梯子（证书被拦截）或本地网关 / 自签名证书时，可在「AI 与对话 → 模型与连接」勾选「跳过 SSL 证书验证」 |

> 502/503/504 等 5xx 错误通常不是软件问题；若「测试连接」成功但发送失败，请把服务商返回的原始错误信息发到 Issue 便于排查。

### 第二步：开始对话

1. 右键桌宠（或托盘菜单）→「AI 对话」。
2. 聊天窗第一次打开时会定位在桌宠旁边，并根据桌宠当前可见形象边界和屏幕边界自动避让。
3. 输入区支持多行输入：`Enter` 发送，`Shift+Enter` 换行；生成中按钮变为「停止」。
4. 默认不跟随：想让它跟着桌宠走，点对话窗左侧栏底部的 **「跟随桌宠」**（收起侧栏时在标题栏里展开）。

聊天窗默认为**新版现代双栏工作台**：左侧是会话导航（新建会话、会话列表、批量管理、跟随桌宠），右侧是消息时间线与输入区，包含：

- 无边框圆角窗口 + 自绘标题栏：角色头像、会话标题与状态（就绪/思考中/生成中）、模型名、收起侧栏、最小化、关闭。
- 会话侧栏：每行会话可切换，⋮ 菜单提供重命名 / 置顶 / 删除；底部有「跟随桌宠」「删除当前会话」「清空当前会话」。
- 消息时间线：用户和桌宠气泡、流式回复、错误与停止状态、复制/重试按钮。
- 输入区：附件（图片/文本拖拽或选择）、Enter 发送 / Shift+Enter 换行、生成中变为「停止」。
- 可在「桌宠设置 → AI 与对话 → 对话窗口」中切换回**经典手机式窗口**。

### 配置 system prompt 和角色 prompt

system prompt 的优先级为：

```text
角色用户自定义 prompt > 角色 manifest 中的 prompt > 全局默认 prompt
```

角色可在以下文件中声明聊天配置：

```text
assets/characters/<character_id>/manifest.json
```

可选字段示例：

```json
{
  "chat": {
    "system_prompt": "你是一个温柔的桌面宠物……",
    "theme_color": "#79C7FF",
    "chat_actions": {
      "thinking": "thinking.webm",
      "success": "success.webm",
      "error": "error.webm"
    }
  }
}
```

非法或缺失的 `theme_color` 会回退为默认蓝色；缺少头像资源时，聊天窗使用角色 ID 首字母生成圆形头像。

### 会话管理

- 会话按角色目录保存。
- 会话标题优先取用户自定义标题（每行会话的 **⋮ 菜单 → 重命名**，可备注会话内容），未自定义时取第一条用户消息，无法生成时使用时间标题。
- 新版窗口的会话列表位于**左侧栏**：点击切换会话，每行 ⋮ 菜单提供重命名 / 置顶 / 删除；左侧栏底部有「跟随桌宠」「删除当前会话」「清空当前会话」；顶部的「开启新对话」新建会话，右侧栏头部按钮可收起侧栏。
- 支持会话搜索、批量管理（多选后置顶 / 删除）；删除带确认框（防误删）。
- 可新建、删除当前会话（带确认）或清空消息。
- 生成过程中会限制切换和删除，避免旧请求污染新会话。
- 停止生成时，未完成的半截 assistant 内容不会作为完整消息保存。
- 旧版手机式聊天窗同样支持重命名（铅笔按钮）与新建/删除/清空。

配置与会话的存放位置（按变体分目录）见 [数据目录](#数据目录)。

## 动画素材与自定义角色

- 动画源是 `assets/characters/<角色ID>/videos/`（内置角色 `dafeiyu`，内置素材口径 `dafeiyu-1.0.0`，106 段 WebM，按 `idle` / `turn` / `move` / `click` / `drag` / `random` 分类）；`assets/characters_gif` 只在构建 GIF 变体时生成，不随仓库维护。
- 角色的名称、prompt、主题色与动作映射写在同目录的 `manifest.json`；没有稳定静态头像时不强制从 WebM/GIF 截首帧，避免启动变慢与打包兼容性问题。
- **只想换角色、不重新打包**：按 [热加载新角色：文件怎么放](#热加载新角色文件怎么放) 把素材放进外部角色目录即可，重新打开右键菜单选中即生效。
- **想从零做一套自己的动画素材**（AI 生成绿幕源视频 → 抠像 → 归一化 → 640×360 透明 WebM，含 GIF 变体生成与新增角色入库的完整流程）：见 [`docs/ASSET-PIPELINE.md`](docs/ASSET-PIPELINE.md)。

## 配置、隐私与安全

- API Key 不会写入日志，也不应放入截图、Issue 或公开配置。
- 默认优先使用系统钥匙串；钥匙串不可用时，设置界面会提示配置文件回退风险。
- 会话文件保存在本地，不实现云端同步。
- OpenAI 兼容接口的错误响应、网络异常和空响应会转换为界面错误状态，并保留用户消息供重试。
- 模型输出按 Markdown 渲染但**不渲染原始 HTML**；不要把不可信的模型输出当作脚本执行。
- 「看看屏幕」与主动识屏的截图只在内存中处理并直接发给你配置的模型服务商，不写入本地文件；本项目的服务端不存在，也不会收到你的数据。
- 截图上的**本地提取文字（OCR）不上云**：识别模型随包携带、离线运行、在子进程里跑（用完即退），图片与识别结果都不出本机；走网络的只有你主动选的「翻译」与「问问肥鱼」。
- **开了代理 / VPN 的用户**：桌宠的联网功能对「系统代理」的反应各不相同——歌词取词会因此超时失效，更新检查却只有走代理才通，本地服务（本机 TTS、DSH 联动）要求保留 `localhost;127.*` 绕过。逐条实测与推荐设置见 [`docs/NETWORK-PROXY-AND-VPN-2026-09-22.md`](docs/NETWORK-PROXY-AND-VPN-2026-09-22.md)。

## 已知限制

- 当前发布只提供 WebM Chat 变体（2026-12-18 起三端只发 Chat 版，无 Chat 版已删除）；GIF 变体（Windows/macOS/Linux）自 v4.0.0 起不再发布——包体约 800 MB，构建、上传与下载成本过高。确有需要的用户请按 [`docs/ONEDIR_PACKAGING.md`](docs/ONEDIR_PACKAGING.md) 自行构建（先运行 `python scripts/convert_to_gif.py --force --clean` 生成素材）。
- 安装包未做代码签名，首次运行时 SmartScreen 可能出现提示，需手动放行；macOS 同样未签名，需 Gatekeeper 放行（右键打开）。
- 当前 macOS 发布只提供 Apple Silicon（arm64）的 onedir .app；Intel Mac 请源码运行或自行构建。
- Linux 发布只提供 x86_64 的 onedir 目录包（WebM Chat 变体），需自行安装少量系统库（见「Linux（x86_64）」一节）；建议在 X11 桌面使用，Wayland 会话下透明/置顶表现取决于桌面合成器。
- macOS / Linux 的真实 GUI 未做实机验收（三端 CI 均为无屏环境），这两个平台请当「预览」对待。
- 当前 AI 对话只实现 OpenAI Chat Completions 兼容协议，不实现 Gemini 原生协议。
- 当前不提供云端同步，也不支持编辑历史消息后重发。
- 直播捕获兼容模式下 OBS 仍可能黑屏（Windows 分层窗口的既有约束，见「直播捕获兼容模式」一节），属预期行为。
- 系统通知仍未接入系统原生弹窗：AI 对话在界面不在前台时走**应用自绘的右下角提示气泡**（各平台的取舍原因见 [`docs/CHANGELOG-ARCHIVE-2026-10.md`](docs/CHANGELOG-ARCHIVE-2026-10.md)）。
- 自言自语文本是本地配置内容，不由模型自动生成情绪或动作。
- 角色资源若缺少静态头像，聊天窗使用角色 ID 首字母回退；不会强制从 WebM/GIF 生成头像。
- AI 对话默认校验 HTTPS 证书（发布包内置 CA 证书库）。开着代理/梯子（Clash 等）被证书拦截、或使用本地网关（LM Studio / Ollama 代理 / 自签名证书）时，若报「SSL: CERTIFICATE_VERIFY_FAILED」，可在「设置 → AI 与对话 → 模型与连接」勾选「跳过 SSL 证书验证」后重试；该选项同时作用于对话、看看屏幕、余额查询与测试连接。仅建议在可信的内网/本地环境中关闭校验。
- 全屏应用会暂时盖住桌宠：浏览器 F11 全屏、网页/视频全屏、游戏（全屏优化/独占渲染）在 Windows 上是系统级置顶行为，任何置顶窗口都会被其覆盖；退出全屏后桌宠自动恢复。
- Windows 上资源管理器重启、分辨率/DPI 变更、休眠唤醒等系统事件偶发导致置顶丢失：程序每 30 秒自检一次，检测到丢失会自动重新置顶（无需手动操作）。
- 鼠标穿透开启期间桌宠无法被点击，也无法通过点击唤回置顶最前；需要交互时请先关闭「鼠标穿透」（托盘菜单切换，开启时桌宠会气泡提示）。

## 反馈与求助

- **报告问题 / 提建议**：[GitHub Issues](https://github.com/PangBai-x/dsh-pet-indesktop/issues)。请附上版本号（「设置」侧栏底部与「设置 → 更新」都会显示当前版本）、系统与桌面环境、复现步骤；能附日志更好——日志是数据目录下的 `pet.log`（位置见 [数据目录](#数据目录)），提交前请扫一眼其中不含 API Key 等隐私内容（程序本身不会把 Key 写进日志）。
- **备用下载渠道**：右键菜单 / 托盘菜单的「更新 / 帮助」下有「检查更新」「GitHub 项目页」「夸克网盘下载」（Windows 备用渠道）。
- **先自查这三处**：[已知限制](#已知限制)、[AI 对话的常见错误码](#常见错误码说明)、[安装常见问题](#windows安装包setupexe)（找不到桌宠、自启不生效）。
- **联网功能异常**（歌词取不到、语音不出声、更新检查失败）先看 [`docs/NETWORK-PROXY-AND-VPN-2026-09-22.md`](docs/NETWORK-PROXY-AND-VPN-2026-09-22.md)：系统代理 / VPN 对不同功能的影响不一样，文档里有 30 秒排查法。
- **旧版本的历史变更**：[版本与变更历史](#版本与变更历史) 与 [`docs/CHANGELOG-ARCHIVE-2026-10.md`](docs/CHANGELOG-ARCHIVE-2026-10.md)。

## 项目来源与素材声明

本项目改自、源于 [PC2005-cloud/dsh-pet](https://github.com/PC2005-cloud/dsh-pet)。桌宠的基础交互思路、动画链行为模型和部分资源组织方式来自原项目，感谢原作者的开源贡献。

DeepSeek 余额显示（气泡/小部件思路）参考了 [MeteorNOX/DeepSeek-Balance-Whale-Widget](https://github.com/MeteorNOX/DeepSeek-Balance-Whale-Widget)，本项目的实现为桌宠内置的轻量版（菜单「DeepSeek 余额」+ 可选自动刷新，通过 DeepSeek 官方 `/user/balance` 接口查询，详见 [DeepSeek API 查询余额文档](https://api-docs.deepseek.com/zh-cn/api/get-user-balance/)）。

当前动画素材已同步参考项目近期更新后的高清 WebM 资源。项目以 WebM 目录为动画源；`assets/characters` 包含 106 个 WebM 动画文件。GIF 目录仅在构建 GIF 变体时生成。后续新增或替换动画时，请更新 WebM，需要构建 GIF 变体时再生成对应 GIF。

第三方素材、组件**与随包分发的第三方二进制**的授权声明见 [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)。

## 许可证与致谢

本项目（鲸鱼娘 fork）自 **v4.4.82** 起采用 **AGPL-3.0-or-later**（见仓库根目录 [`LICENSE`](LICENSE) 与 [`NOTICE`](NOTICE)）；上游 [MerZlin/dsh-pet-indesktop](https://github.com/MerZlin/dsh-pet-indesktop) 的 MIT 版权与许可原文保留于 `NOTICE` 与 [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) 第 0 节，继续适用于上游部分；v4.4.77 及更早的旧 Release 与 tag 已于 2026-12-22 撤回删除，仓库历史重置为单条 AGPL 初始提交（当前仓库与 v4.4.82 起发布物均按 AGPL-3.0-or-later）。第三方素材与组件授权声明见 [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)（角色素材等按各自的 CC BY-NC-SA 类条款，仅限个人非商业使用，不在 AGPL 授权范围内）。

**特别感谢：**

- [PC2005-cloud/dsh-pet](https://github.com/PC2005-cloud/dsh-pet)：参考实现与动画素材基础。
- [MeteorNOX/DeepSeek-Balance-Whale-Widget](https://github.com/MeteorNOX/DeepSeek-Balance-Whale-Widget)：DeepSeek 余额气泡思路参考。
- **贡献者 [ushio2026-alt](https://github.com/ushio2026-alt)**：贡献了 v4.0.0 的现代桌面体验重构（PR #11：新版右键菜单、新版设置、现代双栏 AI 对话窗口、彩蛋入口、多开孵化）、CI 测试时序稳定（PR #12）与彩蛋弹窗时序/图片回退加固（PR #13）。
- **贡献者 [klxxya](https://github.com/klxxya)**：贡献了拖拽物理、全屏自动隐藏、看看屏幕、聊天窗主题背景、裁切取景、文字动画免镜像、置顶看门狗等增强功能（PR #5），v4.0.0 的性能与主动陪伴体系（PR #7：隐藏零功耗、启动懒加载、主动识屏陪伴、Agent 联动、多实例避让）与合并后的加固修复（PR #16），v4.2.1 之后的大批主线工作（灵动岛段化、单进程多宠架构、歌词采样提速等，逐项见 [`docs/RELEASE-v4.3.0.md`](docs/RELEASE-v4.3.0.md) 的致谢）。
- **贡献者 [lscatfish123-cell](https://github.com/lscatfish123-cell)**：贡献了 Windows「自动隐藏任务栏」下桌宠误隐藏的修复（PR #18：全屏判定增加标题栏检查）。
- **v4.3.1 修复批**：贡献者 [klxxya](https://github.com/klxxya)（#271 主宠设置保存、穿透卡死 #277）、[李玉清](https://github.com/lyq1101871677-dev)（#272 macOS 失活时桌宠保持可见）；拖拽弹簧手感批、Markdown 渲染覆盖，以及设置页打磨、截图问答品牌图标、歌词多歌手取词（这几批的提交署名同为 `syf`，与 GitHub 账号的对应关系未经核实，故不并入任何个人条目，记为**本地修复批/贡献记录**）。#271 由 **Xaisx-sys** 报告（含精确代码定位与主/子宠对照实验，直接锁定根因），#272 同族记录见 issue #262（另一处 legacy 鼠标缺陷另立 #275）。逐项见 [`docs/RELEASE-v4.3.1.md`](docs/RELEASE-v4.3.1.md)。
- **Issue 反馈者**：[Viteyun](https://github.com/Viteyun)（图标过小反馈）、[Lorin1470](https://github.com/Lorin1470)（macOS 使用反馈与建议）、[YukidokeAzarea](https://github.com/YukidokeAzarea)（AI 对话报错反馈）、[zangxx66](https://github.com/zangxx66)（macOS 右键菜单反馈）——感谢你们帮助发现并定位问题。
- **所有在 Bilibili 上为本项目提供反馈和建议的观众**：你们的评论、建议与使用反馈是项目持续改进的重要动力。v4.0.0 中的设置自动保存、深色模式适配、会话滚动、看看屏幕同步、气泡层级、托盘同步、锁定/不透明度等多项修复与功能均来自用户实测反馈。

## 版本与变更历史

各版本的完整发布说明按版本归档在 `docs/`，GitHub Releases 同步：

| 版本 | 状态 | 发布说明 |
|---|---|---|
| **v4.3.1** | 已发布（2026-10-17） | [`docs/RELEASE-v4.3.1.md`](docs/RELEASE-v4.3.1.md) |
| **v4.3.0** | 已发布（2026-10-15） | [`docs/RELEASE-v4.3.0.md`](docs/RELEASE-v4.3.0.md) |
| **v4.2.1** | 已发布（2026-09-23） | [`docs/RELEASE-v4.2.1.md`](docs/RELEASE-v4.2.1.md) |
| **v4.2.0** | 已发布（2026-09-10） | [`docs/RELEASE-v4.2.0.md`](docs/RELEASE-v4.2.0.md) |
| v4.1.0 及更早 | 已发布（2026-09-02 及以前） | [GitHub Releases](https://github.com/MerZlin/dsh-pet-indesktop/releases) |

一句话摘要（细节以发布说明为准）：

- **v4.3.1**：v4.3.0 之后的批次——拖拽弹簧阻尼手感（松手不再瞬移、慢速拖拽亚像素实时上屏）、快捷气泡与经典聊天窗接入 Markdown 渲染、**主宠设置页的每宠设置保存真实生效**（#271）、macOS 切到别的应用时桌宠不再消失（#272）、桌宠「看得见但点不到」的穿透卡死修复（#277）、设置页打磨（#280）、截图问答品牌图标（#278）、歌词多歌手取词（#279）、四播放器启动入口与播放器路径（#285）、气泡档案 / `edge-tts >= 7.3.1` / 作者账号区 + Android 0.2.1 测试包（#287）、每屏一窗多屏与「允许桌宠跨屏」（#288，默认关、重启生效）、歌词请求直连首选 + 有界单次回退（#291）、帧序列透明底板档位 v5（#292）、语音合成后端 provider 化（#267，默认仍 `edge`）、零活跃宠物不再静默 + slot0 迁移源清理口径更正（#289）、输入链路两处收尾（#293）、每日一签（抽签，#290：一天一支、一轮 48 天不重不漏）。本版 `config.py` 相对 v4.3.0 **净增 16 个配置键**（1 跨屏 + 9 语音后端 + 2 节日 + 4 每日一签）、删除 0 个。`v4.3.0` 之后的 PR 已全部并入 `main`（最后一批 **#294**：打包修复——**四个变体都随包带 `keyring`**、`LICENSE` 与第三方声明随包）。
- **v4.3.0**：截图提问（框选 → 本地 OCR / 翻译 / 带图多轮问答，HDR 屏截图不再发白雾）、AI 对话增强（Markdown、深度思考、联网搜索、时间感知）、灵动岛段化与第三方段、免打扰模式、天气与网络信息、直播捕获兼容模式；架构上单进程「单合成窗多宠」成为唯一拓扑、旧版右键菜单整体退役。
- **v4.2.1**：v4.2.0 之后并入 57 个已合并 PR——灵动岛重做、语音报时、节日提醒、歌词显示与「歌词对齐」、点击台词朗读与本机语音预缓存、气泡文字大小可调、Harness 服务重启/停止，以及 Windows 关机弹 `0xc0000142`、edge 音色被下架后自动兜底、Linux 屏幕边缘无法贴边等一批关键修复。
- **v4.2.0**：内存与单进程多开（同角色共享解码链）、设置与菜单重构（右键菜单可编排、快捷启动、主题即时生效）、边缘探头 / 黄金回旋 / 撞飞彩蛋 / 省电模式、待办提醒、DSH 富事件状态与探索 Watchdog 控制链。

各版本的**完整亮点与实测数字**以对应发布稿为准（本页只保留一句话摘要）：v4.3.0 的性能与内存实测、v4.2.1 的流畅度/包体数字、v4.2.0 的多开内存实测分别见 [`docs/RELEASE-v4.3.0.md`](docs/RELEASE-v4.3.0.md)、[`docs/RELEASE-v4.2.1.md`](docs/RELEASE-v4.2.1.md)、[`docs/RELEASE-v4.2.0.md`](docs/RELEASE-v4.2.0.md) 的「性能」与「新内容」节。

更早的历史条目（v4.0.x / v3.1.1 及开发期逐条记录）已从本页下沉到 [`docs/CHANGELOG-ARCHIVE-2026-10.md`](docs/CHANGELOG-ARCHIVE-2026-10.md)；逐 PR 的技术细节（含性能实测与实机证据）见 [`docs/INDEX.md`](docs/INDEX.md) 的「PR 报告存档」。

## 开发者与贡献

改代码前先读工程纪律与文档索引，不要只照本页行事：

- [`AGENTS.md`](AGENTS.md)：**工程纪律的权威出处**——项目结构、变更纪律、CI 成本纪律、架构红线、"Context pointers"（改哪块必须先读哪份文档）。
- [`docs/INDEX.md`](docs/INDEX.md)：**全文档入口索引**，每份文档一句话 + 何时必读；找文档先查它，新文档必须在此登记并互链。
- [`docs/DEV-HANDOVER.md`](docs/DEV-HANDOVER.md)：本地运行、改配置、加功能、跑测试、重新打包的流程，外加 §10 的 `pet/` 模块一览、Harness 启动器机制、性能与内存治理口径、坑位清单（自带基线日期，其中的行数/用例数按当时实测算，改动后以实际为准）。
- [`CONTEXT.md`](CONTEXT.md)：领域术语表（Shared UX Contract / Settings System / Menu Action Model 等）。

改对应代码前的必读文档（完整触发表见 `AGENTS.md` 的 "Context pointers"）：

- [`docs/WINDOW_PY_SPLIT_GUIDE.md`](docs/WINDOW_PY_SPLIT_GUIDE.md)：改 `pet/window.py` 前必读（只许瘦不许胖）。
- [`docs/SETTINGS-CHANGE-GATES.md`](docs/SETTINGS-CHANGE-GATES.md)：新增/改动任何设置项前必读。
- [`docs/ASSET-PIPELINE.md`](docs/ASSET-PIPELINE.md)：做/换动画素材（绿幕源视频 → 透明 WebM）与新增角色前必读。
- [`docs/ONEDIR_PACKAGING.md`](docs/ONEDIR_PACKAGING.md)：打包流水线、随包资产与构建门。
- [`docs/PR-REPORT-TEMPLATE.md`](docs/PR-REPORT-TEMPLATE.md) / [`docs/ACCEPTANCE_TESTS.md`](docs/ACCEPTANCE_TESTS.md) / [`docs/BUILD-CI-FAILURE-NOTES-2026-08.md`](docs/BUILD-CI-FAILURE-NOTES-2026-08.md)：PR 报告模板 / 三条验收路径该跑哪些测试 / 三平台打包 CI 的坑与解法汇总（CI 红了先去这里找同类记录）。
- [`docs/PR-MERGE-LESSONS-2026-09-12.md`](docs/PR-MERGE-LESSONS-2026-09-12.md)：合并 PR 前必读（叠放 PR 冲突、两个 PR 合并后才越线的预算/红线、时序测试 flake 纪律）。

### 提交前必过的门（硬要求）

硬要求本身不在本页重复，两处权威出处：[`AGENTS.md`](AGENTS.md)（变更纪律 / CI 成本纪律 / 架构红线 / "Context pointers"）与 [`docs/DEV-HANDOVER.md`](docs/DEV-HANDOVER.md) §8（PR 流程、三份交付证据的判定标准、变更门禁清单）。

一句话版：**推送前过本地三道门**（`ruff` → 全量 `pytest` → 受影响时序测试族高负载复跑 3 遍）；**每个 PR 交三份证据**（修改文件说明 + 实测性能分析 + 实机运行记录，报告写入 `docs/PR-REPORT-<主题>-<YYYY-MM-DD>.md` 并在 [`docs/INDEX.md`](docs/INDEX.md) 登记；纯文档/文案改动可只保留第 1 条，但要在 PR 描述里写明豁免理由）；**架构红线与行数预算**由 `tests/test_architecture.py` 机器守卫（常量值与每次校准的日期、理由都在该文件里，**改前读它，不要照抄别处的旧数字**）；**新增配置键三处登记**（默认值 dict + `reload()` 白名单 + `tests/test_config_schema.py` 快照）。

### 开发结构

`pet/` 模块一览（含各模块职责）、Harness 启动器机制、性能与内存治理口径，统一收在 [`docs/DEV-HANDOVER.md`](docs/DEV-HANDOVER.md) §10 与本页 [性能与内存治理](#性能与内存治理) 一节。

拆代码前先读：[`docs/WINDOW_PY_SPLIT_GUIDE.md`](docs/WINDOW_PY_SPLIT_GUIDE.md)（`window.py` 处于「只许瘦不许胖」的增量拆分公约下）、[`docs/SETTINGS-CHANGE-GATES.md`](docs/SETTINGS-CHANGE-GATES.md)（设置项准入/准出）。

### 测试与验证

在项目根目录执行：

```powershell
pip install -r requirements.txt   # 运行时 + 开发依赖（含 pytest/ruff）
$env:QT_QPA_PLATFORM = "offscreen"
python -m pytest -q
python -m ruff check pet/ tests/
python -m compileall pet packaging scripts
```

- 该跑哪几个文件（设置窗口 / DSH Bridge / Qt 生命周期三条验收路径的精确命令）见 [`docs/ACCEPTANCE_TESTS.md`](docs/ACCEPTANCE_TESTS.md)；全量套件的规模与三端 CI 状态以实际运行为准，不要照抄历史数字。
- 时序测试的写法纪律（事件同步 + 宽预算，禁止固定 sleep、赌目录枚举顺序、用 monotonic 绝对值做回拨算术）见 `AGENTS.md` 与 [`docs/PR-MERGE-LESSONS-2026-09-12.md`](docs/PR-MERGE-LESSONS-2026-09-12.md)。
- 人工验证真实窗口（不设 `offscreen` 直接跑 `python -m pet`）时的自查清单见 [`docs/DEV-HANDOVER.md`](docs/DEV-HANDOVER.md) §10.4。

### 打包发布

发布流水线：**onedir 构建 → zip 绿色版 → Inno Setup 安装包**。onedir 运行期零解压、不产生 `_MEI` 缓存；安装包免管理员、可选安装目录。

```powershell
python -m pip install pyinstaller
# WebM Chat 版（默认变体；三端只发布 Chat 变体）
powershell -ExecutionPolicy Bypass -File scripts\build_onedir.ps1 -Variant webm-chat
```

macOS / Linux 用 `scripts/build_macos.sh` / `scripts/build_linux.sh`（与 CI 共用）；打包入口为 `packaging/pet_entry.py`（无 Chat 入口 `pet_entry_no_chat.py` 已随无 Chat 变体一并删除）。

完整的构建门（编码自检、包体瘦身、Qt 排他、产物 TTS 自检等）、Inno Setup 各变体的编译命令、GIF 变体与三端 CI 构建方式见 [`docs/ONEDIR_PACKAGING.md`](docs/ONEDIR_PACKAGING.md)；打包流程与冒烟要求见 [`docs/DEV-HANDOVER.md`](docs/DEV-HANDOVER.md) §7；历史 onefile 产物的大小与 SHA-256 记录见 [`docs/BUILD_ARTIFACTS-2026-08-22.md`](docs/BUILD_ARTIFACTS-2026-08-22.md)。
