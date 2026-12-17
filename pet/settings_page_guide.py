# -*- coding: utf-8 -*-
"""设置页「按区直找」：旧页分区顺序 + 组描述。

**为什么单独一个模块**：``modern_settings_dialog.py`` 的行数预算（``tests/
test_architecture.py``）没有余量，而本功能的主体是一张「组标题 → 一句人话」的描述表
与一组按布局树取行的遍历器，与对话框框体无关——按本仓库既有口径（``settings_network``
/ ``settings_search`` / ``settings_default_marks`` 都是同一个原因拆出来的）落在这里，
对话框只留一行 ``install(self)`` 接线。

口径：

- **布局顺序而不是创建顺序**：域装配把旧页的行整表捞出来塞进共享卡片时，
  ``findChildren`` 给的是**创建顺序**——两处偶然一致，一处不一致就静默错位。
  ``sections_in_layout_order`` 走真实布局树，与用户在旧页看到的顺序同源。
- **组描述是「这里是什么」的一句人话**：文案全部集中在本模块的 ``SECTION_GUIDE``，
  控件只负责呈现；高级组收起时描述照常可见（否则要先展开才知道里面是什么）。

D90 删除：页内分区跳转条（``_SettingsAnchorBar`` / ``_FlowLayout``）与页尾留白
（``_PastEndPadding``）整套退役——用户口径「删除所有的顶部点击后直接定位功能位置」。
页面回归普通滚动布局，留白与顶部横条都不再有。
"""

from __future__ import annotations

from PySide6.QtWidgets import QLabel, QScrollArea, QWidget

from .settings_widgets import CollapsibleGroup, SettingRow, SettingsSection, SettingsTabContainer


def section_title(section: SettingsSection) -> str:
    """分区的正式标题：高级组在折叠按钮上，普通组在 ``sectionTitle`` 标签上。"""
    if section.toggle is not None:
        return section.toggle.text()
    label = section.findChild(QLabel, "sectionTitle")
    return label.text() if label is not None else ""


def _layout_children(widget) -> list[QWidget]:
    """布局顺序的直接子控件（不是 ``findChildren`` 的创建顺序）。"""
    layout = widget.layout()
    if layout is None:
        return []
    children = []
    for position in range(layout.count()):
        child = layout.itemAt(position).widget()
        if child is not None:
            children.append(child)
    return children


def _is_plain_container(widget) -> bool:
    """没有自己的标题、只是布局层的普通 ``QWidget``（域装配可能先起一层再放卡片）。

    2026-10-14 起「语音」域就是这样：顶层一张「语音报时」平卡 + 节日页自建的卡片组，
    中间隔了一层自建 ``QWidget``。跳转条与组描述都按布局树取材，不穿透这层就会
    「新卡片看不见、跳转条少一格」。
    """
    return type(widget) is QWidget and widget.layout() is not None


def sections_in_layout_order(page) -> list[tuple[str, list[SettingRow]]]:
    """页内所有分区（含折叠框里的子分区）按布局顺序，返回 (标题, 行表)。"""
    found: list[tuple[str, list[SettingRow]]] = []

    def walk(node) -> None:
        for child in _layout_children(node):
            if isinstance(child, SettingsSection):
                found.append((section_title(child), list(child.rows)))
            elif isinstance(child, CollapsibleGroup):
                walk(child.body)
            elif _is_plain_container(child):
                walk(child)

    walk(page)
    return found


def rows_in_layout_order(page) -> list[SettingRow]:
    """页内全部设置行按布局顺序；没被任何分区收走的行按创建顺序垫在后面。"""
    rows = [row for _title, section_rows in sections_in_layout_order(page) for row in section_rows]
    seen = {id(row) for row in rows}
    rows.extend(row for row in page.findChildren(SettingRow) if id(row) not in seen)
    return rows


def tab_container(widget) -> SettingsTabContainer | None:
    """页内容里的页内标签容器（没有就是 ``None``）。"""
    if isinstance(widget, SettingsTabContainer):
        return widget
    return widget.findChild(SettingsTabContainer, "settingsTaskTabs") if widget is not None else None


# --------------------------------------------------------------------------- 组描述
#: 组标题 → 一句人话（显示在组标题 / 折叠头下面，12px 灰字）。
#:
#: 写法：说「这里是什么、改了会怎样」，一句话，不出现黑话（同一判据见
#: ``tests/test_settings_copy_lint.py``）。新增组必须在这里补一行，
#: ``tests/test_settings_page_guide.py`` 的覆盖率守卫会盯住。
SECTION_GUIDE: dict[str, str] = {
    # 角色包不是「设置项」而是素材清单 + 下载动作，文案按用户视角写（不含实现术语）。
    "已安装的角色包": "当前已经装好的角色素材，以及它们占用的空间。",
    "可下载": "可以下载到本机的动画分件；装好后对应的动画就能播放。",
    "作者账号": "BiliBili、抖音与 GitHub（含原作者）。",
    # 常规
    "应用启动": "开机后要不要自动把桌宠叫起来。",
    "窗口与系统": "它压在别的窗口上面还是能被盖住，全屏玩游戏时是藏起来还是让鼠标穿透过去（同时收起提醒），以及桌宠会不会出现在截屏录屏里、能不能被拖到别的显示器上。",
    # 收起时只留一句"这一项做什么"：重启级切换、OBS 捕获方式与作用域全文都在行内，
    # 展开即见（分层是"要不要现在读"，不是删说明）。摘要里不写缩写（黑话 lint 同尺子）。
    "直播捕获（高级）": "让直播工具能枚举并捕获桌宠窗口。",
    # 桌宠
    "显示": "桌宠和它的气泡显示多大、多透明。",
    "动画与移动": "动作播放多快、待机时自己走动还是原地待着。",
    "拖拽与弹射": "拖它、甩它、把它弹出去时的手感。",
    "边缘探头": "拖到屏幕边上，它会探出身子看一眼再缩回去。",
    "多开碰撞": "多只桌宠之间撞来撞去，撞出声音。",
    "碰撞参数（高级）": "调撞击的弹跳、摩擦和力度；数值越小越文静。",
    # 互动
    "点击反馈": "点它一下会发生什么：音效、说句话。",
    # D87：原「输入」组随「鼠标穿透」行删除（开关唯一入口 = 托盘右键）。
    "位置": "锁住之后它就不再被拖动，点它互动照常。",
    "自言自语": "没人理它的时候，它多久冒一句话、说什么。",
    "天气": "在气泡里带上你所在城市的天气。",
    # 菜单
    "内容与布局": "右键菜单长什么样：有哪些项、按什么顺序排。",
    "菜单外观": "菜单的配色、圆角、字体和透明度。",
    "高级配色": "逐项指定浅色、深色菜单的底色与文字色。",
    "彩蛋入口": "菜单里那个小彩蛋，以及它弹出来的图和话。",
    # DSH 连接（D91 起升为一级域：连接/通知与朗读/对话窗口/直播弹幕四页签）
    "DSH 连接": "把对话改由外部服务统一接管（会话、人格、记忆、模型都在那边，桌宠只管显示）；服务未连接会明确提示。识图用的视觉模型也在那边的设置里单独配。",
    "系统通知": "你没在看聊天窗时（切去干别的），回复和失败会弹到桌面右下角；点一下跳回聊天窗。",
    "助手回复朗读": "所有回复（对话、文件解读、截图提问、看看屏幕）要不要念出来；音色、语速跟语音报时用同一套。",
    "对话窗口": "聊天窗的配色、背景图和透明度。",
    # Agent 联动（D91 新一级域：联动开关卡 + 文案与台词；原「自动化与联动」退役）
    # 主动识屏四组在「功能 · 看看屏幕」（D88 起）
    "主动识屏 · 节奏": "它偶尔看看你正在用的软件，说句话。截图不保存；总开关在「看看屏幕」页签的「主动识屏」卡上。",
    "主动识屏 · 什么时候看": "什么时候才看：要不要先闲置才看，以及桌宠处于鼠标穿透状态时算不算数。",
    "主动识屏 · 看哪些软件": "只看你点名的软件；看过留下的痕迹随时能清掉。",
    "主动识屏 · 细调（高级）": "看得多勤、多久搭一次话、一天最多看几次，以及不花钱的试运行。"
                        "预设选「自定义参数」时这些参数才生效；手动改参数保存后会自动落成自定义预设。",
    "文案风格与模板": "它说话是什么风格，以及一份可以整体替换的文案模板。",
    "自定义台词（逐事件文案）": "每个事件各说什么，逐条改；不改也能正常用。",
    "事件气泡文案": "按事件分组的气泡台词，一行一条。",
    # 互动 · 趣味（卡片名仍是「抽签」）
    "抽签": "右键「抽支签」出当天的签，一天一支；这里管开关、要不要念、要不要每天提醒。",
    "快捷键": "给「对话 / 看看屏幕 / 截图提问」各录一个全局组合键；空着就是不绑，右键菜单照常能用。",
    # 语音（2026-10-14 起两页各自自建卡片，标题跟着从「语音报时 · X」变成卡片名）
    # 「语音报时」是域里唯一那张语音卡：语音页自己的小卡（基础设置 / 语音总开关 /
    # 本地语音引擎 / 报时音与气泡 / 台词歌词）**不进域**——它们的行被收进这张平卡，
    # 容器本身被丢弃，所以那些标题在界面上永远不会出现，不能在这里留条目
    # （会被防腐烂用例判为过期）。
    # D92：语音报时归「功能」域（TTS 域只留引擎/凭据），描述只讲报时本身。
    "语音报时": "几点报时、多久报一次；报的时候出不出声、冒不冒气泡、念不念台词。",
    # D92：TTS 域（原「语音」域改名）两个分区
    "语音合成": "总开关：开 = 优先用插件的语音合成、连不上退回本地引擎；关 = 全部语音静音（音效不受影响）。",
    "本地语音引擎": "插件合成不可用时的兜底：用哪个本地引擎、失败要不要回退，以及各引擎的音色与凭据。",
    "何时提醒": "一天提醒几次，或者自己排几个时间点。",
    "提醒哪些日子": "开不开节日提醒、提醒哪些节日。",
    "怎么提醒": "出声念、播动画、附一句诗词，各自开不开。",
    "你的生日": "填了就在当天有专属祝福。",
    "少用项": "自定义节日文案与预览这类偶尔才用的项。",
    # 功能（D91 起模块卡随业务走，本域只剩四块功能设置；文案按用户视角写，不含实现术语）
    "待办提醒": "到点了提醒你该做什么；待办条目在右键菜单「待办提醒」面板里增删改。",
    "拖文件解读": "把文件拖到桌宠身上，它会读一遍并说点什么。",
    # 截图翻译（D87）
    "翻译服务": "截图动作条上那个「翻译」按钮按列表顺序依次尝试；只把识别出的文字发出去，截图原图不出本机。",
}

#: 标题带位置编号的组（D93 起截图翻译的供应商卡是「供应商 1 · 百度」这类动态标题）：
#: 静态表按标题逐字对不上，用前缀兜一句通用的「这里是什么」。前缀命中即用，
#: 不再要求 ``SECTION_GUIDE`` 里逐条登记——否则加一张卡就漏一条描述。
SECTION_PREFIX_GUIDE: tuple[tuple[str, str], ...] = (
    (
        "供应商 ",
        "这一家的编号与密钥；位置就是优先级，排在前面的先尝试，失败才换下一家。",
    ),
)


def guide_text(title: str) -> str:
    """组标题 → 一句描述（先查静态表，再查动态标题前缀；都没有返回空串）。"""
    text = SECTION_GUIDE.get(title, "")
    if text:
        return text
    for prefix, description in SECTION_PREFIX_GUIDE:
        if title.startswith(prefix):
            return description
    return ""


def apply_descriptions(root) -> None:
    """把 ``SECTION_GUIDE`` 注入 ``root``（一个域页的滚动内容）里的分区 / 折叠框。

    ``root`` 是域页 ``settingsScroll`` 的 widget，不是整个对话框：域装配末尾旧的散页
    已被 ``deleteLater``，整框遍历会顺手碰这些待销毁的壳（无害，但没有一处需要它们）。
    标题做键（动态标题走 ``SECTION_PREFIX_GUIDE`` 前缀），缺项留空。
    """
    for section in root.findChildren(SettingsSection):
        section.set_description(guide_text(section_title(section)))
    for box in root.findChildren(CollapsibleGroup):
        box.set_description(guide_text(box.toggle.text()))




def install(dialog) -> None:
    """给每个设置域页注入组描述（域装配末尾调一次）。

    没有 ``settingsScroll`` 的页（如「更新」的命令面板）自然跳过：那不是设置表单，
    没有分区要写描述。
    """
    for index in range(dialog.pages.count()):
        page = dialog.pages.widget(index)
        scroll = page.findChild(QScrollArea, "settingsScroll")
        if scroll is None:
            continue
        apply_descriptions(scroll.widget())
