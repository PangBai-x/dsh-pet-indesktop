# -*- coding: utf-8 -*-
"""侧栏命令按钮：重置设置（D57 合一）+ 配置导出/导入（D57 新增）。

D57 用户口径：原来「重置本宠设置…」「重置全局设置…」两个带作用域的按钮**删掉**，
改成一个「重置设置…」——它把**两个配置面一起重置**（slot 面的每宠偏好 + 全局面
的全局设置；非 slot 路由的宿主只有全局面，自然只重置那一份）。位置不再保留：
全局面重置按既有 G1b 契约回默认落位（确认文案如实写明）。保留面取两支保留集的
并集：AI 对话密钥（keyring 引用不删）、每宠档案/身份/活跃状态、会话历史。

重置完成后**关窗**而不是原地刷新：本对话框的控件是一次性从配置构造的（没有"按配置
重建全部控件"的路径），重置后窗口里全是旧值，而关闭路径会把全部控件整表写回
（``_write_config``）——不闸住就把刚写的默认值静默覆盖回去。D90 起直接关窗（X / Esc）
本来就不写盘，所以重置只走 ``_close_after_external_write()``（落盘在重置里已完成，
关窗是纯收口）；运行中的桌宠由既有的 config watcher → ``reload()`` +
``_apply_external_config_change()`` 链应用默认值。

落盘之外还有两件"只落盘做不到"的收尾（缺一即确认文案里的承诺不成立）：

- **系统登录项按新值收敛**（:func:`sync_system_autostart`）：开机自启是 OS 侧状态，
  配置回默认不会自己关掉注册表/LaunchAgent 里的条目；重置与导入共用同一条通道。
- **运行态对齐**（:func:`_request_runtime_alignment`）：全局面 = 刷新服务
  （``CMD_APPLY_SETTINGS_RESET``，含回默认落位）；slot 面 = 同步偏好/角色
  （``CMD_PROFILE_RESET``）。合一重置两个都发，与"两个面都重置了"一致。

**配置导出/导入**（D57）：导出 = 主配置（``config.json``）整份 JSON 落到用户选的
文件（就是 ``Config.data`` 的形状，可直接再导入）；导入 = 选一个 JSON 文件，
只接受**已知键**（与出厂默认键集取交集，未知键忽略以防外来版本/垃圾键写坏配置），
``version`` 永不导入（迁移判定归属进程自身），覆盖同名项后走与重置相同的收尾
（autostart 收敛 + 运行态对齐 + 关窗收口）。导入前二次确认（覆盖不可撤销）。

实现拆出 ``modern_settings_dialog.py`` 的原因与 settings_file_interpret
同规：主对话框只留一行接线（该文件有行数预算）。
"""

from __future__ import annotations

import json
import logging
from pathlib import Path

from PySide6.QtWidgets import (
    QFileDialog,
    QHBoxLayout,
    QMessageBox,
    QPushButton,
    QWidget,
)

from . import autostart as autostart_mod
from .context_menus.icons import vector_widget_icon

__all__ = [
    "RESET_SCOPE_GLOBAL",
    "RESET_SCOPE_SLOT",
    "create_reset_button",
    "on_reset_clicked",
    "build_reset_confirm_box",
    "confirm_reset",
    "reset_scope_is_slot",
    "resolve_reset_scope",
    "sync_system_autostart",
    "reload_runtime_config",
    "export_config_to_file",
    "import_config_from_file",
]

#: 两个作用域的规范名（与 ``SlotRoutedConfig`` 的闸、与文案一一对应）。
RESET_SCOPE_SLOT = "slot"
RESET_SCOPE_GLOBAL = "global"

#: D57：所有页面一个「重置设置…」（两个配置面一起重置，见模块 docstring）。
RESET_BUTTON_TEXT = "重置设置…"
RESET_TOOLTIP = (
    "把桌宠设置恢复为默认值（每宠偏好与全局设置一起）；"
    "保留 AI 密钥、桌宠档案、会话历史；位置回默认落位。"
)
RESET_TITLE = "重置设置"
RESET_HEADLINE = "将重置设置为默认值（不可撤销）。"
RESET_KEPT = (
    "保留：AI 对话密钥——各服务商的 API Key 与视觉模型 Key（系统钥匙串里的条目不会"
    "删除，每个自定义服务商只保留密钥本身）；每个桌宠的档案、活跃状态与会话历史。"
)
RESET_BODY = (
    "这只桌宠的独立设置（尺寸、速度、音效、气泡、角色）与全局设置（功能开关、聊天"
    "连接、显示设置）一起恢复出厂默认；开机自启按默认关闭。\n"
    "屏幕位置回到默认落位（需要别的位置时拖回去即可）。\n"
    "设置窗口将随即关闭。"
)
# 按钮文案自写而不用 StandardButton.Yes：产品没装 Qt 中文翻译（仓库内无
# QTranslator），标准按钮在中文界面上仍显示 "Yes"，破坏性操作不该让人猜。
RESET_CONFIRM_LABEL = "重置设置"
RESET_CANCEL_LABEL = "取消"

# ---- 配置导出 / 导入（D57）-------------------------------------------------

# 并排一行（D57 用户口径）：两枚半宽按钮必须装进 200px 侧栏的内容区（175px），
# 「配置导出…」+图标 的提示宽是 111px（并排 228px，会把侧栏撑到 253px，
# 720 紧凑窗下「功能」页 416px 的表单必被裁切——实测）。去掉图标与省略号后
# 提示宽 78px（并排 162px，有 13px 余量）；打开对话框的语义由 tooltip 承担。
EXPORT_BUTTON_TEXT = "配置导出"
EXPORT_TOOLTIP = "把当前全部设置导出为 JSON 文件（可直接再导入；不含各桌宠的屏幕位置档案）。"
EXPORT_DIALOG_TITLE = "导出配置"
EXPORT_FAILED_TITLE = "导出配置失败"
EXPORT_DEFAULT_NAME = "dsh-pet-config.json"
IMPORT_BUTTON_TEXT = "配置导入"
IMPORT_TOOLTIP = "从 JSON 文件导入设置，覆盖同名项（只接受本应用认识的配置键）。"
IMPORT_DIALOG_TITLE = "导入配置"
IMPORT_FAILED_TITLE = "导入配置失败"
IMPORT_CONFIRM_TITLE = "导入配置"
#: 确认文案里的占位符 = 可识别键数。
IMPORT_CONFIRM_HEADLINE = "将导入 {count} 项设置并覆盖当前同名项（不可撤销）。"
IMPORT_CONFIRM_BODY = (
    "只导入本应用认识的配置键，未知键忽略；version 永不导入。\n"
    "导入后设置窗口将随即关闭，运行中的桌宠自动应用新值。"
)
IMPORT_CONFIRM_LABEL = "导入"
IMPORT_NO_KEYS_WARNING = "文件里没有可识别的配置项，未做任何修改。"
#: 导入永不触碰的键：迁移判定归属进程自身，外来 version 会把迁移状态打乱。
IMPORT_EXCLUDED_KEYS = frozenset({"version"})


def reset_scope_is_slot(host) -> bool:
    """宿主的配置面是不是**每宠（slot）作用域**——即 ``reset_to_defaults`` 被闸在
    slot 文件上。

    判据 = 配置面是不是 ``SlotRoutedConfig``：只有它把 ``reset_to_defaults`` 闸在
    slot 文件上，文案必须跟着**那道闸**走，而不是跟着实例名走——作用域由路由决定，
    不由实例名决定。按实例名判会把子宠页文案挂到不该挂的进程上，恰好重演 R08——
    文案承诺的作用域 ≠ 实际重置的范围。

    传入的宿主没有配置面（文案断言用的 ``None`` / 测试替身）一律按全局口径。
    轻量：只 import 一个零 Qt 的模块，且它本来就随设置窗口一起被导入
    （``modern_settings_dialog`` 用它的 ``route_settings_config``），不新增任何
    运行期依赖。
    """
    config = getattr(host, "config", None)
    if config is None:
        return False
    from .settings_slot_config import SlotRoutedConfig

    return isinstance(config, SlotRoutedConfig)


def resolve_reset_scope(host, scope=None) -> str:
    """这次点的是哪个作用域：显式 ``scope`` 优先，缺省按宿主配置面判（老调用面兼容）。"""
    if scope in (RESET_SCOPE_SLOT, RESET_SCOPE_GLOBAL):
        return scope
    return RESET_SCOPE_SLOT if reset_scope_is_slot(host) else RESET_SCOPE_GLOBAL


def create_reset_button(host, layout) -> QPushButton:
    """在设置窗侧栏底部创建命令按钮组（D57）：重置设置 + 配置导出 + 配置导入。

    D57 用户口径：原「重置本宠设置…」「重置全局设置…」两个带作用域的按钮删掉，
    改成一个「重置设置…」——两个配置面一起重置（见模块 docstring），破坏性语义
    全部写进同一支确认框。下方「配置导出」「配置导入」两个命令按钮**并排一行**
    （备份 / 迁移配置用，导入前二次确认（覆盖同名项不可撤销））。放侧栏而不是设置页
    行：三者都是命令不是偏好项（docs/SETTINGS-CHANGE-GATES.md 的准入清单明确
    排除命令类），与同侧的「保存并退出」同属应用级操作。
    """
    button = QPushButton(RESET_BUTTON_TEXT, host)
    button.setObjectName("resetDefaults")
    button.setIcon(vector_widget_icon(button, "retry", 16))
    button.setToolTip(RESET_TOOLTIP)
    button.setAutoDefault(False)
    button.setDefault(False)
    button.clicked.connect(lambda: on_reset_clicked(host))
    host.reset_defaults_btn = button
    layout.addWidget(button)

    export_btn = QPushButton(EXPORT_BUTTON_TEXT, host)
    export_btn.setObjectName("exportConfig")
    export_btn.setToolTip(EXPORT_TOOLTIP)
    export_btn.setAutoDefault(False)
    export_btn.setDefault(False)
    export_btn.clicked.connect(lambda: export_config_to_file(host))
    host.export_config_btn = export_btn

    import_btn = QPushButton(IMPORT_BUTTON_TEXT, host)
    import_btn.setObjectName("importConfig")
    import_btn.setToolTip(IMPORT_TOOLTIP)
    import_btn.setAutoDefault(False)
    import_btn.setDefault(False)
    import_btn.clicked.connect(lambda: import_config_from_file(host))
    host.import_config_btn = import_btn

    # D57 用户口径：导出/导入是同一件事的两半（备份/恢复），并排一行而不是各占一行。
    # 包一层容器而不是直接 addLayout：侧栏宽度跟踪（settings_widgets.sidebar_content_width）
    # 只认 itemAt().widget()，嵌套布局会被跳过——容器把自己的 sizeHint（= 两枚按钮
    # 提示宽之和）交给宽度跟踪，放大字体下侧栏才会为这一行变宽。
    pair_row = QWidget(host)
    pair_layout = QHBoxLayout(pair_row)
    pair_layout.setContentsMargins(0, 0, 0, 0)
    pair_layout.setSpacing(6)
    pair_layout.addWidget(export_btn, 1)
    pair_layout.addWidget(import_btn, 1)
    layout.addWidget(pair_row)
    host.export_import_row = pair_row
    return button


def build_reset_confirm_box(parent) -> tuple[QMessageBox, QPushButton]:
    """构造二次确认框（不 exec，便于断言文案与按钮语义）。

    D57：两个配置面一起重置，确认文案是两支旧文案保留集的**并集**（密钥 +
    档案/活跃/历史），位置如实写"回默认落位"（全局面对齐的既有契约）。
    """
    box = QMessageBox(parent)
    box.setIcon(QMessageBox.Icon.Warning)
    box.setWindowTitle(RESET_TITLE)
    box.setText(RESET_HEADLINE)
    box.setInformativeText(f"{RESET_KEPT}\n\n{RESET_BODY}")
    confirm = box.addButton(RESET_CONFIRM_LABEL, QMessageBox.ButtonRole.DestructiveRole)
    cancel = box.addButton(RESET_CANCEL_LABEL, QMessageBox.ButtonRole.RejectRole)
    # 破坏性操作：默认按钮与 Esc 都落在取消上，回车不会误触重置。
    box.setDefaultButton(cancel)
    box.setEscapeButton(cancel)
    return box, confirm


def confirm_reset(parent) -> bool:
    """弹确认框并返回用户是否选择重置（取消/关框一律 False）。"""
    box, confirm = build_reset_confirm_box(parent)
    box.exec()
    return box.clickedButton() is confirm


def sync_system_autostart(host, *, config=None) -> None:
    """把系统登录项收敛到重置后的值（``autostart_wanted`` 默认关闭）。

    与对话框既有的 ``_apply_autostart`` 同一条通道、同一个进程（系统自启是
    OS 侧状态，不需要桌宠运行期配合）；差别只在这里没有"用户勾选值"可比，
    直接按重置后的配置值收敛。系统侧已是目标值时不做任何写入。

    ``config`` 显式给出被重置的全局配置面（全局动作从 slot 页发起时必须传，
    否则读到的会是被路由出去的每宠面）。缺省按作用域取：本宠作用域**不碰 OS**
    ——它一个全局键都没重置，写登录项就是把用户没改过的东西改掉；全局作用域读
    宿主手上的配置面。

    **开机自启对任意宠都生效**（``autostart_wanted`` 是全局键，系统登录项只有一份），
    所以这里不再按"实例名非空"拒绝——那条旧判据的本意是"子宠页控件置灰"，而控件
    已经不置灰了（2026-10-10 终审 A04-b）。
    """
    if config is None:
        if reset_scope_is_slot(host):
            return
        config = getattr(host, "config", None)
    if config is None:
        return
    wanted = bool(config.get("autostart_wanted", False))
    if autostart_mod.is_enabled() == wanted:
        return
    if autostart_mod.set_enabled(wanted) is False:
        QMessageBox.warning(
            host,
            "开机自启设置失败",
            "写入开机自启失败：可能被安全软件拦截。\n"
            "可在设置页的「开机自启」开关里重试，或检查安全软件/系统优化工具的拦截记录。",
        )


def reload_runtime_config(*configs) -> bool:
    """重置级运行态对齐**之前**，把运行期配置从磁盘拉齐。返回是否真的重载过。

    为什么必须在对齐前做（B1）：对齐的落点要经 ``cfg.save()`` **整表**落盘（legacy
    是 ``win.go_default_corner`` → ``save_position``，overlay 是退出时的
    ``save_position``）。而设置进程是"先写默认值、再写对齐指令"两步目录事件，主
    进程的事件处理顺序是「先消费指令（立刻对齐并落盘）、后按 300ms 去抖排 reload」
    ——对齐那一刻运行期那份 Config 还停在重置前的旧值，一次整表落盘就把刚落盘的
    默认值全部覆盖回去（``no_move`` / ``pet_opacity`` / ``stream_capture_mode`` …），
    重置被静默抵消。

    ``reload()`` 本身是既有的"外部变更合并"口（键清单见 ``Config.reload``），与
    watcher 随后那一拍同源，重复调用幂等。多个候选里同一份配置只重载一次（生产
    路径 ``win.cfg`` 与 ``shell.config`` 常常就是同一个对象）。

    无 ``reload`` 接口的假配置/测试替身跳过（对齐照跑，行为不比修复前更差）。
    """
    reloaded = False
    seen: set[int] = set()
    for config in configs:
        if config is None or id(config) in seen:
            continue
        seen.add(id(config))
        reload_fn = getattr(config, "reload", None)
        if not callable(reload_fn):
            continue
        try:
            reload_fn()
        except Exception:
            logging.exception("恢复默认设置：运行态配置重载失败，对齐可能被旧值覆盖")
            continue
        reloaded = True
    return reloaded


def _request_runtime_alignment(host, scope=None) -> None:
    """全局reset刷新服务；本宠reset同步偏好/角色并保位置，关闭目标不复活。

    全局作用域一律 ``CMD_APPLY_SETTINGS_RESET`` + ``target=None``：全局 reset 影响
    所有桌宠的运行态，落点不挑哪一只——按宿主身份回填 target 会让"从 slot0 页点的
    全局 reset"变成"只刷 slot0"（而 slot0 可能压根没在活跃清单里，消费端直接跳过，
    刷新静默不发生）。
    """
    resolved = resolve_reset_scope(host, scope)
    slot_scope = resolved == RESET_SCOPE_SLOT
    parent = host.parentWidget()
    callback = getattr(parent, "on_settings_reset", None)
    if callable(callback) and not slot_scope:
        callback()
        return
    from .overlay_settings_command import (
        CMD_APPLY_SETTINGS_RESET,
        CMD_PROFILE_RESET,
        slot_from_instance_id,
        write_command,
    )

    if not slot_scope:
        if not write_command(host.config.dir, CMD_APPLY_SETTINGS_RESET, target=None):
            logging.warning("恢复默认设置：全局刷新指令写盘失败，等待配置监听或重启应用")
        return
    target = slot_from_instance_id(host.config.instance_id)
    if target is None:
        logging.warning("恢复默认设置：本宠身份里没有 slot 编号，跳过运行态同步指令")
        return
    if not write_command(host.config.dir, CMD_PROFILE_RESET, target=target):
        logging.warning(
            "恢复默认设置：运行态同步指令写盘失败，这只桌宠要等下次刷新才会用上新默认值")


def on_reset_clicked(host) -> bool:
    """按钮处理（D57 合一口径）：确认 → **两个配置面**重置落盘 → 运行态对齐 → 关窗。

    slot 路由的宿主重置 slot 面（每宠偏好）+ 全局面（``config.json``）；
    非 slot 路由（legacy 整表身份 / 诊断身份）只有全局面，自然只重置那一份。
    取消或任一面落盘失败都返回 False 且对磁盘零副作用（调用方据此决定关不关窗）。
    """
    if not confirm_reset(host):
        return False
    config = getattr(host, "config", None)
    slot_config = config if reset_scope_is_slot(host) else None
    global_config = None
    if config is not None:
        from .settings_slot_config import global_config_of

        global_config = global_config_of(config)
    targets = [target for target in (slot_config, global_config) if target is not None]
    if not targets:
        QMessageBox.warning(
            host,
            RESET_TITLE + "失败",
            "没有可重置的配置面。\n\n配置路径："
            + str(getattr(config, "path", "未知")),
        )
        return False
    for target in targets:
        if not target.reset_to_defaults():
            QMessageBox.warning(
                host,
                RESET_TITLE + "失败",
                "配置未能写入磁盘，设置未重置。\n\n配置路径：" + str(target.path),
            )
            return False
    logging.info("设置已恢复默认（重置面数=%s）：%s", len(targets),
                 ", ".join(str(target.path) for target in targets))
    sync_system_autostart(host, config=global_config)
    # 运行态对齐只发**全局**一条（CMD_APPLY_SETTINGS_RESET，target=None）：
    # 指令文件是单槽位、后写覆盖先写——若再补一条 slot 的 PROFILE_RESET 会把
    # 重定位指令顶掉（全局 reset 的回默认落位就静默失效）。slot 文件的偏好变化
    # 由既有的 config watcher → reload 链应用。
    _request_runtime_alignment(host, RESET_SCOPE_GLOBAL)
    # 关窗收口（D90 起关窗本身不写盘，控件里的旧值不会覆盖刚写入的默认值）；
    # 走 ``_close_after_external_write`` 是为了统一外部写入后的关闭语义。
    host._close_after_external_write()
    return True


def export_config_to_file(host) -> bool:
    """「配置导出」：主配置（``config.json``）整份 JSON 落到用户选的文件。

    导出内容就是 ``Config.data`` 的形状——导入端可以直接吃回来。用户取消选择
    文件 = 静默返回（没有操作发生，不需要提示）；写盘失败显式告警（红线 7）。
    """
    config = getattr(host, "config", None)
    if config is None:
        QMessageBox.warning(host, EXPORT_FAILED_TITLE, "没有可导出的配置面。")
        return False
    from .settings_slot_config import global_config_of

    global_config = global_config_of(config)
    path, _ = QFileDialog.getSaveFileName(
        host, EXPORT_DIALOG_TITLE, EXPORT_DEFAULT_NAME, "JSON (*.json);;所有文件 (*)")
    if not path:
        return False
    try:
        Path(path).write_text(
            json.dumps(global_config.data, ensure_ascii=False, indent=2) + "\n",
            encoding="utf-8",
        )
    except Exception:
        logging.warning("配置导出失败：%s", path, exc_info=True)
        QMessageBox.warning(
            host,
            EXPORT_FAILED_TITLE,
            "配置未能写入所选文件。\n\n" + str(path),
        )
        return False
    logging.info("配置已导出：%s", path)
    return True


def _applicable_import_keys(data: dict) -> dict:
    """导入数据里本应用认识且允许导入的键（未知键与 ``version`` 除外）。"""
    from .config import Config

    known = set(Config._initial_data())
    return {
        key: value for key, value in data.items()
        if key in known and key not in IMPORT_EXCLUDED_KEYS
    }


def _import_confirm(host, count: int) -> bool:
    """导入前的二次确认框（覆盖同名项不可撤销；独立函数便于测试打桩）。"""
    box = QMessageBox(host)
    box.setIcon(QMessageBox.Icon.Warning)
    box.setWindowTitle(IMPORT_CONFIRM_TITLE)
    box.setText(IMPORT_CONFIRM_HEADLINE.format(count=count))
    box.setInformativeText(IMPORT_CONFIRM_BODY)
    confirm = box.addButton(IMPORT_CONFIRM_LABEL, QMessageBox.ButtonRole.DestructiveRole)
    cancel = box.addButton(RESET_CANCEL_LABEL, QMessageBox.ButtonRole.RejectRole)
    box.setDefaultButton(cancel)
    box.setEscapeButton(cancel)
    box.exec()
    return box.clickedButton() is confirm


def import_config_from_file(host) -> bool:
    """「配置导入」：JSON 文件 → 覆盖同名已知键 → 与重置相同的收尾。

    只接受已知键（与出厂默认键集取交集；``version`` 永不导入），外来版本/垃圾键
    不会写坏配置；导入前二次确认（覆盖同名项不可撤销）。成功后与重置同一条收尾：
    autostart 收敛 + 运行态对齐 + 闸门关窗（控件值已陈旧，同 reset 的理由）。
    """
    config = getattr(host, "config", None)
    if config is None:
        QMessageBox.warning(host, IMPORT_FAILED_TITLE, "没有可导入的配置面。")
        return False
    path, _ = QFileDialog.getOpenFileName(
        host, IMPORT_DIALOG_TITLE, "", "JSON (*.json);;所有文件 (*)")
    if not path:
        return False
    try:
        raw = json.loads(Path(path).read_text(encoding="utf-8"))
    except Exception:
        logging.warning("配置导入失败（文件不是有效 JSON）：%s", path, exc_info=True)
        QMessageBox.warning(
            host,
            IMPORT_FAILED_TITLE,
            "所选文件不是有效的 JSON 配置。\n\n" + str(path),
        )
        return False
    if not isinstance(raw, dict):
        QMessageBox.warning(
            host,
            IMPORT_FAILED_TITLE,
            "所选文件的顶层不是键值结构，不是本应用的配置文件。\n\n" + str(path),
        )
        return False
    applicable = _applicable_import_keys(raw)
    if not applicable:
        QMessageBox.warning(host, IMPORT_FAILED_TITLE, IMPORT_NO_KEYS_WARNING)
        return False
    if not _import_confirm(host, len(applicable)):
        return False
    for key, value in applicable.items():
        config.set(key, value)
    if not config.save():
        QMessageBox.warning(
            host,
            IMPORT_FAILED_TITLE,
            "配置未能写入磁盘，导入未生效。\n\n配置路径：" + str(config.path),
        )
        return False
    logging.info("配置已导入（%s 项）：%s", len(applicable), path)
    from .settings_slot_config import global_config_of

    sync_system_autostart(host, config=global_config_of(config))
    _request_runtime_alignment(host, RESET_SCOPE_GLOBAL)
    host._close_after_external_write()
    return True
