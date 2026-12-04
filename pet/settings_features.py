# -*- coding: utf-8 -*-
"""功能模块的启用/停用卡片（**重启后生效**）——构造器 + staged 状态机。

**为什么单独成模块**：``modern_settings_dialog.py`` 有硬行数预算且明文规定
「再往上帝类里塞新页面时只许降不涨」。对话框里只留接线（构造 + 保存委托），
卡片本体与 pending 集在这里（与 ``character_packs_page`` 同规）。

**D91：不再有独立的「功能模块」页**。用户口径是「开关跟着功能走」——卡片由本模块
统一构造、统一 staged 写回，但分别挂到各业务域：
Agent 联动 / DSH 连接 / 常规·窗口与系统 / 看看屏幕 / 文件识别。
随之退役的还有顶部说明条（「勾选的功能重启桌宠后生效…」）、「全部开启 / 全部关闭」
快捷按钮与核心能力说明区——页面没了，这些只服务于模块页的引导也一并删除。
每张卡自己的「· 待重启生效」标记保留：拨动后仍要能看见改动尚未生效。

**staged 语义**：卡片上的开关只改内存里的 pending 集，不碰配置；对话框的
``_write_config`` 在统一 save 之前调 :meth:`FeaturesPage.write_to_config`，
由它把 pending 集与盘上「下次启动」值（``feature_activation.pending_enabled``）
比较——不同才 ``config.set``，复用统一保存链。取消/关窗不保存即丢弃，
不存在「即点即写」。本次运行的功能不受本页影响（激活快照在启动早期冻结）。

**卡片不是 SettingRow**：启用/停用不是逐键偏好而是整模块的激活选择（一个键装
14 个模块的集合），套 SettingRow 会被「每个设置行必须归属某个域」的契约当成
漏登记的设置项——与角色包卡片的 ``_InfoRow`` 同一理由。
"""
from __future__ import annotations

import logging

from PySide6.QtCore import Qt
from PySide6.QtWidgets import QFrame, QHBoxLayout, QLabel, QVBoxLayout, QWidget

from .feature_activation import CURRENT_VERSION, pending_enabled
from .features import FEATURES, normalize_enabled, resolve_dependencies, toggleable_features
from .settings_widgets import ToggleSwitch

log = logging.getLogger(__name__)

#: D91：全部可停用模块的卡片都由业务页承载（本模块只负责构造与 staged 写回）：
#: Agent 联动 / DSH 连接 / 看看屏幕 / 文件识别。
#: D96：system_tools 改 pinned（入口只剩右键「回收内存」），不再有卡。
#: 保留这个常量是为了让测试与调用方有一个「卡片去向」的单一真相源。
EXTERNAL_CARDS: tuple[str, ...] = (
    "vision",
    "proactive",
    "file_interpret",
    "agent_link",
    "live",
)


def _badge_text(spec) -> str:
    badges = []
    if spec.needs_brain:
        badges.append("对接")
    elif spec.needs_network:
        badges.append("联网")
    if spec.needs_paid:
        badges.append("可能要花钱/凭据")
    if spec.needs_external_process:
        badges.append("会拉起外部程序")
    return " · ".join(badges)


class FeatureCard(QFrame):
    """一个功能模块一张卡。

    布局：左 名称+徽标 / 一句话说明 / 依赖提示行，右侧开关。
    ``label`` / ``hint_label`` 与 SettingRow 同形暴露（搜索/可访问性的既有口径）。
    """

    def __init__(self, spec, parent=None):
        super().__init__(parent)
        self.spec = spec
        self.setObjectName(f"featureCard_{spec.id}")
        outer = QHBoxLayout(self)
        outer.setContentsMargins(14, 12, 14, 12)
        outer.setSpacing(12)

        main = QVBoxLayout()
        main.setContentsMargins(0, 0, 0, 0)
        main.setSpacing(4)
        head = QHBoxLayout()
        head.setSpacing(8)
        self.label = QLabel(spec.name, self)
        self.label.setObjectName("settingLabel")
        head.addWidget(self.label, 0)
        # 「待重启生效」：卡片勾选与打开本页时不一致时点亮——用户拨完开关就能看见
        # 「这个改动还没生效」，不会以为开关失灵（热键尤其容易误解）。
        self.pending_mark = QLabel("· 待重启生效", self)
        self.pending_mark.setObjectName("settingHint")
        self.pending_mark.setVisible(False)
        head.addWidget(self.pending_mark, 0)
        badge = _badge_text(spec)
        if badge:
            badge_label = QLabel(badge, self)
            badge_label.setObjectName("settingHint")
            head.addWidget(badge_label, 0)
        head.addStretch(1)
        main.addLayout(head)
        self.hint_label = QLabel(spec.desc, self)
        self.hint_label.setObjectName("settingHint")
        self.hint_label.setWordWrap(True)
        main.addWidget(self.hint_label)
        if spec.entry_names:
            # 「对应：」行——关掉这张卡后具体哪些东西会消失（用户词汇，不列动作 id）
            entries = QLabel("对应：" + "、".join(spec.entry_names), self)
            entries.setObjectName("settingHint")
            entries.setWordWrap(True)
            main.addWidget(entries)
        self.dep_hint = QLabel("", self)
        self.dep_hint.setObjectName("settingHint")
        self.dep_hint.setWordWrap(True)
        self.dep_hint.setVisible(False)
        main.addWidget(self.dep_hint)
        outer.addLayout(main, 1)

        self.toggle = ToggleSwitch(self)
        self.toggle.setObjectName(f"featureToggle_{spec.id}")
        self.toggle.setAccessibleName(f"启用{spec.name}")
        outer.addWidget(self.toggle, 0, Qt.AlignmentFlag.AlignTop)

    def set_dep_hint(self, text: str) -> None:
        self.dep_hint.setText(text)
        self.dep_hint.setVisible(bool(text))

    def set_pending(self, pending: bool) -> None:
        """勾选与「打开本页时」不同 → 点亮「待重启生效」。"""
        self.pending_mark.setVisible(bool(pending))


class FeaturesPage(QWidget):
    """功能模块卡片的构造器 + staged 状态机（D91 起不再作为可见页）。

    卡片构造完先隐藏，由各业务域 ``setVisible(True)`` 认领；本控件本身不进任何
    域页布局，域装配末尾会被统一隐藏（不占窗口）。
    """

    def __init__(self, dialog):
        super().__init__(dialog)
        self.setObjectName("settingsFeaturesPage")
        self._dialog = dialog
        self._pending: list[str] = [
            fid for fid in pending_enabled(dialog.config)
            if fid in FEATURES and not FEATURES[fid].pinned
        ]
        #: 打开本页时的启用集：卡片标记「待重启生效」的基准（页面开着的期间，
        #: 只有用户真的拨动过、且与基准不同的卡片才点亮）。
        self._baseline: set[str] = set(self._pending)
        self._cards: dict[str, FeatureCard] = {}
        #: 全部卡片都由业务页承载（D91）；仍由本页统一 staged/write_to_config。
        self.external_cards: dict[str, FeatureCard] = {}

        for spec in toggleable_features():
            card = FeatureCard(spec, self)
            card.toggle.setChecked(spec.id in self._pending)
            card.toggle.toggled.connect(
                lambda checked, fid=spec.id: self._on_card_toggled(fid, checked))
            self._cards[spec.id] = card
            # 先隐藏、由业务页接手 parent；未接手时也不该冒出顶层窗
            card.setVisible(False)
            self.external_cards[spec.id] = card
        # D89：看看屏幕是主动识屏的前置——关掉前者，后者的开关不可选
        vision_card = self._cards.get("vision")
        proactive_card = self._cards.get("proactive")
        if vision_card is not None and proactive_card is not None:
            vision_card.toggle.toggled.connect(self._sync_proactive_enabled)
            self._sync_proactive_enabled()
        self._refresh_dep_hints()

    # ------------------------------------------------------------ pending 集
    def pending(self) -> list[str]:
        """当前内存里的「下次启动」启用集（未落盘）。"""
        return list(self._pending)

    def _on_card_toggled(self, feature_id: str, checked: bool) -> None:
        if checked and feature_id not in self._pending:
            self._pending.append(feature_id)
        elif not checked and feature_id in self._pending:
            self._pending.remove(feature_id)
        self._refresh_pending_marks()
        self._refresh_dep_hints()

    def _sync_proactive_enabled(self, _checked: bool | None = None) -> None:
        """看看屏幕关着 → 主动识屏开关不可选。"""
        vision_card = self._cards.get("vision")
        proactive_card = self._cards.get("proactive")
        if vision_card is not None and proactive_card is not None:
            proactive_card.toggle.setEnabled(vision_card.toggle.isChecked())

    # ------------------------------------------------------------ 依赖提示
    def _refresh_dep_hints(self) -> None:
        """如实显示硬依赖：被勾选的功能缺谁，就在**被依赖者**的卡下挂一行小字。

        保存不强制拦（blocked 模块运行时自然不可用），但 UI 不许装没看见。
        """
        blocked = resolve_dependencies(self._pending).blocked
        for fid, card in self._cards.items():
            dependents = [FEATURES[other].name
                          for other, missing in blocked.items() if fid in missing]
            text = "、".join(f"「{name}」" for name in dependents) + "需要它才能用" \
                if dependents else ""
            card.set_dep_hint(text)

    def _refresh_pending_marks(self) -> None:
        """每张卡：勾选与打开本页时不同 → 「待重启生效」。"""
        current = set(self._pending)
        for fid, card in self._cards.items():
            card.set_pending((fid in current) != (fid in self._baseline))

    # ------------------------------------------------------------ 保存
    def write_to_config(self, config) -> None:
        """把 pending 集写进 ``config``（**不自己 save**，复用对话框的统一保存链）。

        有改动才 ``config.set``（未改动不碰——避免无谓写盘触发主进程 watcher）。
        盘上已判定的未知模块 ID（降级/再升级场景）原样保留在启用集末尾
        （SPEC §4「未知 ID 不执行但保留」）；形状损坏的值在用户**未改动**时一字不动，
        用户改了就按用户的明确选择整值提交。
        """
        disk_pending = {
            fid for fid in pending_enabled(config)
            if fid in FEATURES and not FEATURES[fid].pinned
        }
        if set(self._pending) == disk_pending:
            return
        unknown: list[str] = []
        raw = config.data.get("feature_activation")
        if isinstance(raw, dict) and isinstance(raw.get("enabled"), list):
            try:
                _known, unknown = normalize_enabled(raw["enabled"])
            except ValueError:
                # 元素级损坏：用户的明确选择覆盖损坏值（等价于 write_enabled 的口径）
                log.info("功能模块激活：启用列表元素损坏，按功能页的明确选择重写")
                unknown = []
        enabled = list(dict.fromkeys([*self._pending, *unknown]))
        config.set("feature_activation", {"version": CURRENT_VERSION, "enabled": enabled})


def build_content(dialog) -> QWidget:
    """构造卡片与 staged 状态机（由设置对话框调用，保存走对话框的统一写回）。"""
    return FeaturesPage(dialog)
