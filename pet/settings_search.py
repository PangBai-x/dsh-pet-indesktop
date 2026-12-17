# -*- coding: utf-8 -*-
"""设置搜索的候选集扩展（设置页第四刀，2026-10-08）：折叠组标题 + 用户口语别名。

**为什么单独一个模块**：``modern_settings_dialog.py`` 的行数预算（``tests/
test_architecture.py``）只剩 3 行余量，而本功能的主体是一张「口语词 → 行键」别名表
加一段组标题归纳逻辑，与对话框框体无关——按本仓库既有口径（``settings_default_marks``
``settings_network`` 都是同一个原因拆出来的）
落在这里，对话框只留一行接线。

第一刀遗留的两个 0 命中问题，本模块一次解决：

1. **折叠组标题不在索引里**：搜索索引原本只有「行 label + hint + objectName」，
   于是搜「启动项」/「碰撞参数」/「网络延迟检测」这类**组名** 0 命中——组名存在，
   但从来没进过索引。
2. **用户口语与行文案不一致**：行标题写「开机自启」「自定义背景图片」「AI 对话」，
   用户说「开机启动」「壁纸」「快捷键」，两边对不上就 0 命中。

口径（主代理裁决）：

- **候选集三源**：① 行自身 label / hint / objectName 的关键词命中（既有行为，一字
  未改）；② **可折叠组标题**命中（``SettingsSection(advanced=True)`` 与
  ``CollapsibleGroup``）→ 该组**全部行**入候选，回车逐行可达（展开折叠、切页内标签
  仍走 ``_search_settings`` 里既有的祖先链机制，本模块只决定「哪些行进候选」）；
  ③ 口语别名命中 → 别名指向的行。
- **次序**：关键词 → 组标题 → 别名，三源各自保持 ``rows`` 的原次序，跨源**去重保序**
  （组标题命中的行常常同时是关键词命中，同一行只算一次）。关键词永远排最前，所以
  「首次命中」以及既有的域跳转 / 页内标签切换与改动前逐位一致——新增两源只会**追加**
  候选，不会顶掉已有首次命中。
- **只索引可折叠组**：普通小标题（未 ``advanced`` 的 ``SettingsSection``）不入索引。
  它们本来就在首屏可见，不存在「搜到了但看不见」的问题，纳进来只会让「显示」「背景」
  这类半截词把整组行灌进候选。
- **别名表人工策展**：不做拼音 / 分词引擎、不引入新依赖。命中方向是**别名 ⊂ 查询**
  （「怎么看网速」也能命中），反向不算——否则「网」这种单字会把命中放大到失控。
- 行键取 ``SettingRow.objectName()`` 去掉 ``settingRow_`` 前缀；别名目标行在本次
  ``rows`` 里不存在时静默跳过（no-chat 打包变体的设置窗没有 AI 页，密钥行就不在）。
- 本模块**不碰任何配置**：只读行的文案与控件归属，返回候选行列表，与配置键 / 默认值 /
  依赖语义无关。
"""

from __future__ import annotations

from .settings_widgets import CollapsibleGroup, SettingRow, SettingsSection

#: 别名 → 目标行键（``settingRow_`` 之后的部分）。一个口语词可以指向多行。
#:
#: 每条都要有「真实用户会这么说」的理由，且**只收关键词命中覆盖不到的词**——
#: 行文案里已经写着的说法（「穿透」「背景」「台词」）加了也只是
#: 空转，留着反而让这张表看起来比实际覆盖更广。已考察并**有意不收**的词与理由：
#:
#: - 穿透：「鼠标穿透」「鼠标穿透时仍识屏」两行文案里都有
#:   「穿透」，关键词已命中；别名不能替用户挑其中一行，加了等于没加。
#: - 唱歌 / 歌词：音乐功能已按 D27 整体摘除（无对应设置行），无需别名。
#: - 背景：已有「自定义背景图片」「背景色」「填充方式」等行文案含「背景」；真正
#:   关键词覆盖不到的是「壁纸」（见下表）。
#: - 重置 / 恢复默认：「恢复默认设置…」是侧栏按钮而不是设置行，搜索候选集只装
#:   ``SettingRow``，给不出行的落点——本刀不做（要做得先把按钮纳入候选模型，
#:   那是另一件事，不该顺手塞进搜索）。
ROW_ALIASES: dict[str, tuple[str, ...]] = {
    # 行 label 是「开机自启」，用户写「开机启动」「自启动」都搜不到——「自启」与
    # 「启动」同义不同序，子串匹配认不出。
    "开机启动": ("autostart",),
    "自启动": ("autostart",),
    # 对话窗背景主题在代码里、在用户嘴里都叫「壁纸」，设置页行 label 写的是
    # 「自定义背景图片」——「壁纸」二字整份设置页文本里没有。
    "壁纸": ("chat_background_file",),
    # 2026-10-08 行标题重写（14 行）后，老用户记忆里的旧说法在新文案里已经一个字都
    # 不剩，关键词命中覆盖不到——逐条补回来，免得改完标题老用户搜不着。
    # 「dry-run 验证模式」→「试运行（只记日志、不花钱）」
    "dry-run": ("proactive_dry_run",),
    "验证模式": ("proactive_dry_run",),
    # 「窗口停留门限（秒）」→「在同一窗口停多久才看（秒）」（「停留」还在 hint 里）
    "门限": ("proactive_dwell",),
    # 「关怀冷却间隔」→「两次搭话至少间隔」（「关怀」还在 hint 里）
    "冷却": ("proactive_cooldown",),
    # 「最小请求间隔（秒）」→「两次识屏最短间隔（秒）」
    "最小请求": ("proactive_min_interval",),
    # D89 修订：「开启主动识屏」设置行退役（唯一开关是功能卡，卡片不进搜索候选）。
    # 短词「主动识屏」仍由高级组标题「主动识屏 · 细调（高级）」命中；补的是长说法
    # 「开启主动识屏」，落到该页签第一行设置（节奏预设）。
    "开启主动识屏": ("proactive_preset",),
    # 「视觉配置」别名随「识屏用单独的看图模型」行退役（D83：视觉模型配置归 DSH
    # 插件设置）——旧词没有去向，搜「视觉配置」0 候选是正确行为（与「菜单模式」同口径）。
    # 「菜单模式」别名随「菜单版本」行一起退役（2026-10-08 旧版菜单删除）：
    # 设置页不再有菜单模式这一项，别名留着只会给一个不存在的行空转。
    # 「质量倍率」→「体重倍率」（hint 写的是「质量加权倍率」，连不成词）
    "质量倍率": ("collision_mass_scale",),
    # 「弹性系数」→「撞后弹力」
    "弹性": ("collision_restitution",),
    # 「信息槽 / 峰谷」别名随灵动岛（D52）与余额（D51）退役。
    # 「Agent 音效联动 → AI 编程助手提示音」随提示音整体退役（D91）——旧词没有
    # 去向，搜「音效联动」0 候选是正确行为。
    # 2026-10-18 用户视角实测的 0 命中词。分三类：
    # ① 新功能的叫法：行标题只写「AI 对话 / 看看屏幕 / 截图提问」，说明里写「组合键」，
    #    用户张口就是「快捷键」「热键」——整个设置页文本里没有这两个词。三个动作是三
    #    行，别名必须**全指**：只指一行等于替用户挑了一个动作。
    "快捷键": ("hotkey_open_chat", "hotkey_look_screen", "hotkey_screen_capture"),
    "热键": ("hotkey_open_chat", "hotkey_look_screen", "hotkey_screen_capture"),
    # ② 「跨屏」说明里的词是「显示器 / 那块屏」，用户说的是「副屏」「多屏」——单字
    #    「屏」在不收之列（会把「屏幕」类行全灌进来），两个词都指向唯一那张跨屏开关。
    "副屏": ("cross_screen",),
    "多屏": ("cross_screen",),
    # ③ **域名的搜索**：侧栏域的名字不进索引（`SETTINGS_DOMAIN_NAV` 是导航标签，
    #    不是行文案），于是照着侧栏念域名的人 0 命中。每个域名指到该域里最有代表性的
    #    那一行，理由逐条写：
    #    DSH 连接（D91 新一级域，原「AI 与对话」）= 「启用 DSH 原生后端」+
    #    对话窗口（对话外观也在这域）。键写小写：查询在 ``find_matches`` 里已
    #    lowered，别名表按小写比对（同 ``dry-run``）。
    #    TTS（D92 起「语音」域改名）：照侧栏念 TTS / 语音合成的人落到语音引擎行
    #    （4.4.62 起总开关已删，域里只剩本地引擎）。
    "tts": ("voice_chime_tts_backend",),
    "语音合成": ("voice_chime_tts_backend",),
    "dsh 连接": ("dsh_enabled", "chat_ui_style"),
    "dsh连接": ("dsh_enabled", "chat_ui_style"),
    #    旧域名「AI 与对话」（D91 已退役，内容并入 DSH 连接）：老用户照旧念法搜，
    #    落点跟行走（连接 + 对话窗口）。
    "ai 与对话": ("dsh_enabled", "chat_ui_style"),
    #    Agent 联动（D91 新一级域，原「自动化与联动」）= 表达风格（文案与台词的
    #    首行；模块开关是功能卡，不进搜索候选）。旧域名落点同样跟行走。
    "agent 联动": ("dialogue_mode",),
    "agent联动": ("dialogue_mode",),
    "文案与台词": ("dialogue_mode",),
    "自动化与联动": ("dialogue_mode",),
    #    功能卡不进搜索候选（它们不是 SettingRow）：直播弹幕卡（D91 起在 DSH 连接）
    #    用别名落到同域的代表行，至少把用户带到正确的域页。
    #    D96：系统工具卡已退役（模块 pinned，入口只剩右键「回收内存」），「系统工具」
    #    这个词不再有设置落点——搜索「回收内存」由行内别名指不到任何行，属于菜单
    #    能力，不在这里硬凑一个假落点。
    "直播弹幕": ("dsh_enabled",),
    "弹幕": ("dsh_enabled",),
    #    文件识别 = 「拖文件后询问解读」（该域只有 2 行，它就是整个域的功能本体，
    #    「进度汇报间隔」是它的从属参数）。
    "文件识别": ("file_interpret_enabled",),
    #    截图翻译（D87）：域名不是侧栏域（是「功能」域里的页内标签），照标签名念
    #    也要能命中——D92 起「翻译」指「添加供应商」行；具体服务名指到它的凭据行，
    #    同时带上「添加供应商」兜底：D93 起供应商是实例列表，用户可能把某一家的卡
    #    全删了（那时凭据行不存在，仍要把他带到能加回来的那一行）。
    "截图翻译": ("translation_add_provider",),
    "翻译": ("translation_add_provider",),
    "百度翻译": ("translation_baidu_appid", "translation_add_provider"),
    "阿里云翻译": ("translation_aliyun_access_key_id", "translation_add_provider"),
    #    D94 起凭据行的标题直接写字段名（appid / key），中文「密钥」不再出现在行文案里，
    #    照中文念的人会 0 命中——用别名落到同页的「添加供应商」行（那里能一眼看到
    #    下面每张卡的 key 框）。
    "密钥": ("translation_add_provider",),
    # 「检查更新」**有意不收**：它是「更新」页上的按钮（`pet/update_settings.py` 的
    # `check_button`），不是 `SettingRow`——命令类控件不进搜索候选集（与侧栏的
    # 「恢复默认设置 / 保存并退出」同一口径）。要让它可搜得先给按钮建落点，另一件事。
}

_ROW_PREFIX = "settingRow_"


def row_key(row: SettingRow) -> str:
    """行的键（``settingRow_`` 之后的部分），与别名表 / 配置归属用的是同一套。"""
    return row.objectName()[len(_ROW_PREFIX):]


def fold_group_titles(row: SettingRow, memo: dict | None = None) -> list[str]:
    """该行（含其上层 widget）所属的**可折叠组**标题，由内到外；普通小标题不算。

    普通小标题（未 ``advanced`` 的 ``SettingsSection``）不入索引，理由见模块 docstring。

    ``memo`` 是可选缓存（一次搜索内共享的 ``widget → 标题表``）：同一组的几十行共享
    同一条上半段祖先链，逐行重走全程在 200+ 行的设置页上要花几毫秒（每一跳都要跨到
    C++ 问一次 ``parentWidget``）。不传就逐行真走，语义完全相同。
    """
    cache = {} if memo is None else memo
    path = []
    node = row
    while node is not None and node not in cache:
        path.append(node)
        node = node.parentWidget()
    titles: list[str] = list(cache[node]) if node is not None else []
    for step in reversed(path):
        title = _own_fold_title(step)
        if title:
            titles = [title, *titles]
        cache[step] = list(titles)
    return titles


def _own_fold_title(widget) -> str:
    """widget 自己是不是可折叠组；是就给出它的标题（否则 ``""``）。"""
    if isinstance(widget, CollapsibleGroup):
        return widget.toggle.text()
    if isinstance(widget, SettingsSection) and widget.advanced:
        return widget.toggle.text()
    return ""


def _row_text(row: SettingRow) -> str:
    """既有索引口径：行 label + hint + objectName（小写，供子串匹配）。

    **作用域标注也算进来**（``scope_note``，「影响所有桌宠」这类）：它原本拼在 hint
    末尾、因此本来就在索引里（搜「所有桌宠」能命中那几行），拆成独立标注只是换了呈现
    位置，不该从搜索里掉出去。标注不存在时是空串，索引口径逐字不变。
    """
    note = getattr(row, "scope_note", None)
    note_text = note.text() if note is not None else ""
    return f"{row.label.text()} {row.hint_label.text()} {note_text} {row.objectName()}".lower()


def _alias_targets(query: str) -> set[str]:
    """查询里说到的口语别名指向的行键（别名 ⊂ 查询；反向不算，见模块 docstring）。"""
    return {
        target
        for token, targets in ROW_ALIASES.items()
        if token in query
        for target in targets
    }


def find_matches(rows, query: str) -> list[SettingRow]:
    """候选行（关键词 → 折叠组标题 → 口语别名，去重保序）；空查询返回空表。

    ``rows`` 传对话框构建期取的那一份 ``_search_rows``：候选集与域导航重建前的行
    登记表保持同源，别名目标也因此不会指向已被替换的行壳。
    """
    lowered = str(query or "").strip().lower()
    if not lowered:
        return []
    targets = _alias_targets(lowered)
    keyword_hits = [row for row in rows if lowered in _row_text(row)]
    group_memo: dict = {}  # 一次搜索内共享：同组几十行的祖先链只走一次
    group_hits = [
        row for row in rows
        if any(lowered in title.lower() for title in fold_group_titles(row, group_memo))
    ]
    alias_hits = [row for row in rows if row_key(row) in targets]
    ordered: list[SettingRow] = []
    seen: set[int] = set()
    for row in keyword_hits + group_hits + alias_hits:
        if id(row) in seen:
            continue
        seen.add(id(row))
        ordered.append(row)
    return ordered
