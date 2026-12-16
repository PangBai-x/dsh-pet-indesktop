# -*- coding: utf-8 -*-
"""设置页「角色与素材」——角色包列表与整包下载。

**为什么单独成模块**：``modern_settings_dialog.py`` 有硬行数预算且明文规定
「再往上帝类里塞新页面时只许降不涨」。对话框里只留三行接线，页面本体在这里。

数据侧（:func:`installed_packs`）是纯函数、可单测；Qt 部分只负责把数据画出来 +
把下载丢到后台线程（绝不在 GUI 线程下载/解压）。
"""
from __future__ import annotations

import json
import logging
import os
import re
import threading
from pathlib import Path

from PySide6.QtCore import QObject, Qt, Signal
from PySide6.QtGui import QPixmap
from PySide6.QtWidgets import (QFrame, QHBoxLayout, QLabel, QProgressBar,
                               QPushButton, QVBoxLayout, QWidget)

from . import pack_download as pd
from .settings_widgets import SettingsSection
from .updater import UPDATE_REPO, _trusted_https_url

ENV_REGISTRY = "PET_PACK_REGISTRY"

#: 素材包清单地址（按序尝试）。清单随仓库 main 分支更新——**发新素材包不需要
#: 用户更新应用**（这是清单不内置的原因）。``PET_PACK_REGISTRY`` 环境变量仍可
#: 整体覆盖（测试/自建源）。
#:
#: 链路设计（实机踩出来的）：jsdelivr 三镜像优先（国内拉小文件快，但新清单要等
#: main 合并 + 缓存刷新，且偶发不可达）；**Release 资产地址兜底**（首次发布后就
#: 永远存在，jsdelivr 404/不可达时用户不至于看到空页）。主清单以 main 为准，
#: Release 副本由发布脚本同步（见 docs/PACK-PUBLISHING.md §3）。
#:
#: **R23 / 2026-12-15 起指本仓库**（原为上游 ``MerZlin/dsh-pet-indesktop``）：
#: 素材包改由我们自己发布（core+extra1..6 合并成一个整包），上游那份清单里的
#: 分件地址已不是当前发行，继续跟着它走只会让用户装回旧的分件形态。
DEFAULT_REGISTRY_URLS: tuple[str, ...] = (
    f"https://cdn.jsdelivr.net/gh/{UPDATE_REPO}@main/packs-index.json",
    f"https://fastly.jsdelivr.net/gh/{UPDATE_REPO}@main/packs-index.json",
    f"https://gcore.jsdelivr.net/gh/{UPDATE_REPO}@main/packs-index.json",
    f"https://github.com/{UPDATE_REPO}/releases/download/assets-v1/packs-index.json",
)


def registry_urls() -> list[str]:
    """清单地址列表（按序尝试）；环境变量覆盖时只有一条。"""
    override = os.environ.get(ENV_REGISTRY, "").strip()
    if override:
        return [override]
    return list(DEFAULT_REGISTRY_URLS)


def _version_tuple(text: str) -> tuple[int, ...]:
    nums: list[int] = []
    for piece in str(text).strip().lstrip("vV").split("."):
        try:
            nums.append(int(piece))
        except ValueError:
            nums.append(0)
    return tuple(nums)


def app_supports(app_min: str) -> bool:
    """当前应用版本是否满足包的 ``app_min``（不满足的包显示但置灰，不隐藏）。"""
    from .updater import APP_VERSION
    have, want = _version_tuple(APP_VERSION), _version_tuple(app_min or "0")
    n = max(len(have), len(want))
    return have + (0,) * (n - len(have)) >= want + (0,) * (n - len(want))


def _on_use_clicked(version_dir, button: QPushButton | None = None) -> None:
    """按钮回调：写活动包指针（**重启后生效**），结果**显示在按钮上**。

    终审：激活失败只记日志 = 用户以为成功了。成功 → 按钮变「已选择，重启后生效」
    并置灰；被拒（core 不闭环）→ 按钮恢复并显示原因。
    """
    try:
        ok = use_pack(version_dir)
    except Exception:      # noqa: BLE001 - 激活失败不该炸设置页
        logging.getLogger(__name__).warning('激活素材包失败', exc_info=True)
        ok = False
    if button is not None:
        if ok:
            button.setText("已选择，重启后生效")
            button.setEnabled(False)
        else:
            button.setText("使用这套（core 不完整，不可激活）")
            button.setEnabled(True)
    if not ok:
        logging.getLogger(__name__).warning('激活素材包被拒绝（core 不闭环？）: %s', version_dir)


def use_pack(version_dir) -> bool:
    """把已装的一套设为**活动包**（"使用这套"）。**重启后生效**。

    装完不自动切：这一步是用户显式选择。core 不闭环的版本会被 `set_active`
    拒绝（返回 False），页面据此提示而不是假装成功。播放进程在下次启动时
    校验指针并应用（PACK-MARKET-DESIGN-v2 §3：首版不做热切换）。
    """
    from . import character_pack as cp
    return cp.set_active(Path(version_dir))


def characters_root() -> Path:
    """角色包安装根目录（**固定用户数据目录**）。

    优先级：``PET_PACK_DIR`` 环境变量（测试/自定义）→ 用户数据目录下的
    ``characters/``（``catalog.user_characters_dir()``，产品发现链认这里）。

    早期版本直接写内置 ``assets/characters``（受保护、升级被覆盖）；
    后来取第一个外部根（exe 同目录/cwd）——可能受保护装不上、换工作目录
    就装丢（终审点名）。现在固定落用户数据目录。
    """
    override = os.environ.get("PET_PACK_DIR", "").strip()
    if override:
        return Path(override)
    from .catalog import user_characters_dir
    return user_characters_dir()


def installed_packs(root: Path | str | None = None) -> list[dict]:
    """扫描已安装角色包：``<root>/<id>/<version>-<variant>-<WxH>/character.json``。

    返回按 id/版本排序的字典列表；索引读不出的目录跳过（不让一条坏包掀翻列表）。
    """
    base = Path(root) if root is not None else characters_root()
    out: list[dict] = []
    if not base.is_dir():
        return out
    for index_path in sorted(base.glob("*/*/character.json")):
        try:
            index = json.loads(index_path.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            continue
        if not isinstance(index, dict):
            continue
        folder = index_path.parent
        clips = index.get("clips") or []
        parts: dict[str, int] = {}
        total_bytes = 0
        for clip in clips:
            part = str(clip.get("part") or "core")
            parts[part] = parts.get(part, 0) + 1
            total_bytes += int(clip.get("bytes") or 0)
        out.append({
            "id": str(index.get("id") or folder.parent.name),
            "name": str(index.get("name") or index.get("id") or folder.parent.name),
            "folder": folder.name,
            "path": folder,
            "canvas": index.get("canvas") or [0, 0],
            "pipeline": index.get("pipeline") or "",
            "clips": len(clips),
            "parts": parts,
            "bytes": total_bytes,
        })
    # 「当前使用」= active.json 指针指向的那套（不是版本号最高的那套）
    for row in out:
        row["active"] = _is_active(row["path"])
    out.sort(key=lambda r: (r["id"], r["folder"]))
    return out


def _is_active(folder: Path) -> bool:
    """该版本是否是所在角色的活动包（读 `active.json`，坏指针一律 False）。"""
    pointer = folder.parent / "active.json"
    try:
        doc = json.loads(pointer.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return False
    return isinstance(doc, dict) and doc.get("use") == folder.name


def _fmt_mb(n: int) -> str:
    return f"{n / 1048576:.0f} MB" if n else "—"


#: 画布 → 用户能读的画质档名（720p 高清包落地时同一张表直接生效）
_QUALITY_LABELS = {(640, 360): "标清", (1280, 720): "高清"}


def _quality_label(canvas) -> str:
    return _QUALITY_LABELS.get((int(canvas[0]), int(canvas[1])),
                               f"{canvas[0]}×{canvas[1]}")


def _friendly_error(text) -> str:
    """下载失败的人话版（URL / 字节数 / 异常细节不甩到用户脸上）。"""
    t = str(text)
    if "磁盘空间不足" in t:
        return t
    if "另一个下载" in t or "另一个安装" in t:
        return "另一个下载任务正在进行，请稍候"
    if "未完成的安装事务" in t:
        return "上次安装未收尾，请重启应用后重试"
    if "sha256 不符" in t or "校验失败" in t:
        return "下载内容校验失败，请重试"
    if "字节数不符" in t or "没有可用的下载地址" in t or "urlopen" in t.lower():
        return "网络连接多次中断（已保留断点），请重试"
    # 兜底：URL 一律抹成「下载源」，只留短句
    return re.sub(r"https?://\S+", "下载源", t)[:80]


def _parse_part_filename(path: Path) -> tuple[str, str] | None:
    """从压缩包文件名解析 ``(角色 id, 版本目录名)``。

    发布门产物的命名是 ``<id>-<version>-<variant>-<WxH>.<part>.zip``
    （``shenshen-2.0.0-base-640x360.extra3.zip``）。

    **只作为老包的兜底**（那时 ``part.json`` 里没有 version/variant）。新包一律
    以 :func:`archive_identity` 为准——文件名是给用户看的，可以随便取。
    """
    m = re.match(r"^([A-Za-z0-9_-]+)-([0-9][A-Za-z0-9._-]*)-([A-Za-z0-9_-]+)-(\d+x\d+)\.[A-Za-z0-9_-]+\.zip$",
                 path.name)
    if not m:
        return None
    cid, version, variant, wh = m.group(1), m.group(2), m.group(3), m.group(4)
    return cid, f"{version}-{variant}-{wh}"


def archive_identity(path: Path) -> dict | None:
    """认一个素材包的身份：``{id, version, variant, canvas}``；认不出给 ``None``。

    **先读包内的 ``part.json``**（新包自带 version/variant），读不到才退回按
    文件名解析（老包，文件名是发布约定）。这样文件名就只是**显示名**：用户把
    包改名成「鲸鱼娘女仆标清2.0.zip」也能装对地方，不会因为猜不出目录名被拒
    （用户口径：「改成鲸鱼娘女仆标清2.0.zip，那可下载里应该也是这个名字」）。

    为什么不让用户随便命名也能装：安装目录由 ``id`` + ``version-variant-WxH``
    决定，猜错就等于装成"另一个包"（与已装的那套并存，白占一份磁盘）。
    """
    try:
        import zipfile
        with zipfile.ZipFile(path) as zf:
            doc = json.loads(zf.read("part.json"))
    except (OSError, KeyError, ValueError):
        return None
    if not isinstance(doc, dict):
        return None
    canvas = doc.get("canvas")
    if (not isinstance(canvas, (list, tuple)) or len(canvas) != 2
            or any(not isinstance(v, int) or isinstance(v, bool) or v <= 0
                   for v in canvas)):
        return None
    cid = str(doc.get("id") or "").strip()
    if not cid or any(ch in cid for ch in ("/", "\\", ":")) or cid.startswith(".."):
        return None                      # id 直接拼进安装路径，必须是单段
    version = str(doc.get("version") or "").strip()
    variant = str(doc.get("variant") or "").strip() or "base"
    if version:
        return {"id": cid, "version": version, "variant": variant,
                "canvas": (int(canvas[0]), int(canvas[1]))}
    parsed = _parse_part_filename(path)
    if parsed is None:
        return None
    cid_from_name, folder = parsed
    version_from_name, _, rest = folder.partition("-")
    variant_from_name, _, wh = rest.rpartition("-")
    if (cid_from_name, wh) != (cid, f"{canvas[0]}x{canvas[1]}"):
        return None                      # 文件名与包内身份打架：不猜，直接拒
    return {"id": cid, "version": version_from_name, "variant": variant_from_name,
            "canvas": (int(canvas[0]), int(canvas[1]))}


def _identity_folder(ident: dict) -> str:
    """身份 → 版本目录名（``2.0.0-base-640x360``，与 ``Pack.folder_name()`` 同口径）。"""
    w, h = ident["canvas"]
    return f"{ident['version']}-{ident['variant']}-{w}x{h}"


class _LocalInstaller(QWidget):
    """「从本地文件安装…」：选一个素材包 zip，走与应用内下载**完全相同**的安装闸
    （解包预算 / 结构校验 / 发行身份 / 能播验证 / 事务安装）。"""

    done = Signal(str, bool)

    def __init__(self, parent=None, *, on_installed=None, on_changed=None):
        super().__init__(parent)
        self._on_installed = on_installed
        self._on_changed = on_changed
        self._btn = QPushButton("从本地文件安装…", self)
        self._btn.clicked.connect(self._pick)
        self._status = QLabel("", self)
        self._status.setObjectName("settingHint")
        self.done.connect(self._on_done)

    def button(self) -> QPushButton:
        return self._btn

    def status(self) -> QLabel:
        return self._status

    def _pick(self) -> None:
        from PySide6.QtWidgets import QFileDialog
        selected, _ = QFileDialog.getOpenFileName(
            self, "选择素材包", str(Path.home()),
            "素材包 (*.zip)")
        if not selected:
            return
        path = Path(selected)
        ident = archive_identity(path)
        if ident is None:
            self._status.setText(
                "认不出这个包：文件名需为 <角色>-<版本>-<变体>-<宽x高>.<分件>.zip，"
                "或包里的 part.json 带 version（例如 shenshen-2.0.0-base-640x360.full.zip）")
            return
        cid, folder = ident["id"], _identity_folder(ident)
        self._btn.setEnabled(False)
        self._status.setText("安装中…")

        def work() -> None:
            try:
                target = characters_root() / cid / folder
                info = pd.install_part(path, target)
                self.done.emit(f"已安装 {info['clips']} 段，重启后生效", True)
            except Exception as exc:      # noqa: BLE001 - 失败要显示给用户
                self.done.emit(f"失败：{_friendly_error(exc)}", False)

        threading.Thread(target=work, daemon=True, name="pack-local-install").start()

    def _on_done(self, text: str, ok: bool) -> None:
        # 按钮/状态标签可能已随卡片重建被删（逻辑对象活着、可见对象死了）：
        # 与 _RegistryLoader._emit 同纪律，死了就丢，_rerender 会重建出新状态。
        try:
            self._status.setText(text)
            # 本地安装完成后按钮必须**恢复可点**（P2：离线/清单为空时页面
            # 没有 _entries 不会重建入口，不许一次成功后入口永久禁用）
            self._btn.setEnabled(True)
        except RuntimeError:
            pass
        if ok:
            for cb in (self._on_installed, self._on_changed):
                if cb is not None:
                    try:
                        cb()
                    except Exception:      # noqa: BLE001
                        logging.getLogger(__name__).debug('装完刷新失败', exc_info=True)


#: 状态徽标（rich text 彩色圆点；蓝=当前使用、绿=已安装、灰=未安装、黄=需升级）
_BADGE_ACTIVE = "<span style='color:#3a7bd5'>●</span> 当前使用"
_BADGE_NONE = "<span style='color:#999999'>○</span> 未安装"
_BADGE_INSTALLED = "<span style='color:#3d9a50'>●</span> 已安装"


def _preview_pixmap(target: Path) -> QPixmap | None:
    """包预览图：core 的 idle 第一段首帧（96×54；读不到就给 None，卡片显示占位）。"""
    try:
        idle_root = Path(target) / "anim" / "idle"
        if not idle_root.is_dir():
            return None
        for clip in sorted(idle_root.iterdir()):
            frame = clip / "f_0001.webp"
            if frame.is_file():
                pm = QPixmap(str(frame))
                if not pm.isNull():
                    return pm.scaled(96, 54, Qt.AspectRatioMode.KeepAspectRatio,
                                     Qt.TransformationMode.SmoothTransformation)
    except OSError:
        pass
    return None


class _PackCard(QFrame):
    """一个素材包一张卡（复用 ``settingsCard`` 样式令牌）。

    布局：左预览图 96×54，右侧 标题+徽标 / 信息行 / 操作按钮 / 进度条 / 折叠明细。
    下载进度（``progress_value`` 信号）驱动真进度条——不展开也看得见（用户拍板
    的包行进度要求的卡片化落地）。
    """

    def __init__(self, title: str, badge: str, info: str, *,
                 preview: QPixmap | None = None, parent=None):
        super().__init__(parent)
        self.setObjectName("settingsCard")
        outer = QHBoxLayout(self)
        outer.setContentsMargins(14, 12, 14, 12)
        outer.setSpacing(12)
        preview_label = QLabel(self)
        preview_label.setFixedSize(96, 54)
        if preview is not None:
            preview_label.setPixmap(preview)
        else:
            preview_label.setText("无预览")
            preview_label.setObjectName("settingHint")
            preview_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        outer.addWidget(preview_label, 0, Qt.AlignmentFlag.AlignTop)

        right = QVBoxLayout()
        right.setContentsMargins(0, 0, 0, 0)
        right.setSpacing(4)
        head = QHBoxLayout()
        title_label = QLabel(title, self)
        title_label.setObjectName("settingLabel")
        head.addWidget(title_label, 1)
        badge_label = QLabel(badge, self)
        badge_label.setObjectName("settingHint")
        head.addWidget(badge_label, 0, Qt.AlignmentFlag.AlignRight)
        right.addLayout(head)
        self._info = QLabel(info, self)
        self._info.setObjectName("settingHint")
        self._info.setWordWrap(True)
        right.addWidget(self._info)
        self._actions = QHBoxLayout()
        self._actions.setSpacing(8)
        right.addLayout(self._actions)
        self._bar = QProgressBar(self)
        self._bar.setRange(0, 100)
        self._bar.setValue(0)
        self._bar.setVisible(False)
        right.addWidget(self._bar)
        self._extra = QVBoxLayout()
        self._extra.setContentsMargins(0, 0, 0, 0)
        right.addLayout(self._extra)
        outer.addLayout(right, 1)

    def add_action(self, widget: QWidget) -> None:
        self._actions.addWidget(widget)

    def add_extra(self, widget: QWidget) -> None:
        self._extra.addWidget(widget)

    def set_progress(self, got: int, total: int) -> None:
        """数值进度（0..total）：下载中显示进度条，其它时刻藏起来。"""
        if total > 0 and 0 <= got < total:
            self._bar.setVisible(True)
            self._bar.setValue(min(99, got * 100 // max(1, total)))
        else:
            self._bar.setVisible(False)

    def hide_progress(self) -> None:
        self._bar.setVisible(False)

    def set_info(self, text: str) -> None:
        self._info.setText(text)


def _safe_card_done(card: _PackCard, static_hint: str, text: str, ok: bool) -> None:
    """下载收尾写卡片：卡片可能已随 _rerender 被 deleteLater（P1 复核），
    与 _RegistryLoader._emit 同纪律——死了就丢，重建的新卡自有正确状态。"""
    try:
        card.hide_progress()
        card.set_info(static_hint if ok else text)
    except RuntimeError:
        pass


class _Downloader(QWidget):
    """一个素材包一个下载按钮（后台线程，进度经 signal 回主线程）。

    **整包一个按钮**（用户口径：「不用分一键下载全部和逐个下载了」）：合并包
    上架后，分件（core/extra1…）只是内部标识，用户面前只有一个压缩包。按钮上
    写的就是**压缩包名**，和下载页卡片标题、落盘文件名是同一个字符串。

    纪律照旧：绝不在 GUI 线程下载/解压；装完由 ``on_installed``（重建已安装
    区块）与 ``on_changed``（重铺清单行）收尾。
    """

    done = Signal(str, bool)
    #: 进度也必须经 signal 回主线程——在 worker 线程里直接 setText 是跨线程碰
    #: QWidget（Qt 不允许，轻则警告重则崩）。
    progressed = Signal(str)
    #: 数值进度（got, total）：卡片进度条用。
    progress_value = Signal(object, object)

    def __init__(self, pack, parts, target_dir: Path, parent=None, *,
                 on_installed=None, on_changed=None):
        super().__init__(parent)
        self._pack = pack
        self._parts = list(parts)
        self._target = target_dir
        self._on_installed = on_installed
        self._on_changed = on_changed
        total = sum(p.bytes for p in self._parts)
        self._btn = QPushButton(f"下载（{_fmt_mb(total)}）", self)
        self._btn.clicked.connect(self._start)
        self._status = QLabel("", self)
        self._status.setObjectName("settingHint")
        self.done.connect(self._on_done)
        self.progressed.connect(self._status.setText)

    def button(self) -> QPushButton:
        return self._btn

    def status(self) -> QLabel:
        return self._status

    def _start(self) -> None:
        self._btn.setEnabled(False)
        self._status.setText("下载中…")

        def work() -> None:
            try:
                if _pack_installed(self._target, self._parts):
                    self.done.emit("已安装，重启后生效", True)
                    return
                missing = [p for p in self._parts
                           if p.name not in _installed_part_names(self._target)]
                # 磁盘不足预检（终审：几百 MB 的东西下到一半才发现放不下是最差的
                # 失败方式）。压缩包 + 解包余量（清单带 unpacked_bytes 时按真实
                # 解包体积 +20%）
                probe = self._target
                while not probe.exists() and probe != probe.parent:
                    probe = probe.parent
                import shutil
                free = shutil.disk_usage(probe).free
                need = (sum(p.bytes for p in missing)
                        + int(sum((p.unpacked_bytes or p.bytes) for p in missing) * 1.2))
                if free < need:
                    raise pd.DownloadError(
                        f"磁盘空间不足：约需 {need // 1048576} MB，剩余 {free // 1048576} MB")
                for part in missing:
                    archive = pd.download_part(
                        part, self._target,
                        progress=lambda got, total: (
                            self.progressed.emit(
                                f"下载中 {got // 1048576}/{total // 1048576} MB"
                                f"（{got * 100 // max(1, total)}%）"),
                            self.progress_value.emit(got, total)))
                    pd.install_part(archive, self._target)
                    try:
                        archive.unlink()
                    except OSError:
                        pass
                # 重启生效：装完只改磁盘与指针，播放进程下次启动时校验并应用
                self.done.emit("已安装，重启后生效", True)
            except Exception as exc:      # noqa: BLE001 - 失败要显示给用户
                self.done.emit(f"失败：{_friendly_error(exc)}", False)

        threading.Thread(target=work, daemon=True,
                         name=f"pack-dl-{self._pack.id}").start()

    def _on_done(self, text: str, ok: bool) -> None:
        # 按钮/状态标签可能已随卡片重建被删（逻辑对象活着、可见对象死了）：
        # 与 _RegistryLoader._emit 同纪律，死了就丢，_rerender 会重建出新状态。
        try:
            self._status.setText(text)
            self._btn.setEnabled(not ok)
        except RuntimeError:
            pass
        if ok:
            for cb in (self._on_installed, self._on_changed):
                if cb is not None:
                    try:
                        cb()
                    except Exception:      # noqa: BLE001 - 刷新失败不改下载结果
                        logging.getLogger(__name__).debug('装完刷新失败', exc_info=True)


#: 注册表响应体积上限：无上限 `read()` 会被一个坏源拖住（也可能吃满内存）。
#: 注册表是几 KB 的清单，1 MiB 已经非常宽松（终审第四轮 B12）。
MAX_REGISTRY_BYTES = 1024 * 1024


def _fetch_registry_text(url: str) -> str:
    """取注册表正文（**限体积 + 来源白名单**）。超限直接报错，不做"截断后解析"。

    清单地址也要过可信 URL 校验（终审：清单是整个信任链的根，不能什么 URL
    都 urlopen）——官方默认地址与 ``PET_PACK_REGISTRY`` 覆盖都必须 https 且
    主机在白名单里。
    """
    if not _trusted_https_url(url):
        raise ValueError(f"清单地址不在可信白名单（必须 https + 官方主机）: {url}")
    from .pack_download import trusted_urlopen
    with trusted_urlopen(url, timeout=20) as resp:      # noqa: S310 - 已过白名单+逐跳校验
        raw = resp.read(MAX_REGISTRY_BYTES + 1)
    if len(raw) > MAX_REGISTRY_BYTES:
        raise ValueError(f"注册表超过体积上限 {MAX_REGISTRY_BYTES} 字节")
    return raw.decode("utf-8")


def _registry_parts(urls) -> list[tuple[pd.Pack, pd.Part]]:
    """按序拉注册表并摊平成 (pack, part) 列表；全部失败抛最后一个错误。

    拉取、JSON 解码、结构校验（``parse_registry``）都在**同一个逐源尝试边界**
    里（P2：第一个源返回合法 JSON 但清单结构不合法时，不许就此放弃镜像组——
    换下一个源，全灭才报错）。
    """
    last: Exception | None = None
    for url in urls:
        try:
            data = json.loads(_fetch_registry_text(url))
            out: list[tuple[pd.Pack, pd.Part]] = []
            for pack in pd.parse_registry(data):
                for part in pack.parts:
                    out.append((pack, part))
            return out
        except Exception as exc:      # noqa: BLE001 - 换下一个镜像
            last = exc
            continue
    raise ValueError(str(last) if last else "没有可用的清单地址")


class _RegistryLoader(QObject):
    """注册表**后台拉取**（终审 B12：设置页构造时同步联网会卡住整个窗口）。"""

    loaded = Signal(object)      # list[(pack, part)]
    failed = Signal(str)

    def __init__(self, urls, parent=None):
        super().__init__(parent)
        self._urls = list(urls)

    def start(self) -> None:
        threading.Thread(target=self._run, daemon=True, name="pack-registry").start()

    def _run(self) -> None:
        try:
            entries = _registry_parts(self._urls)
        except Exception as exc:      # noqa: BLE001 - 失败要显示给用户
            self._emit(self.failed, str(exc))
            return
        self._emit(self.loaded, entries)

    @staticmethod
    def _emit(signal, payload) -> None:
        """设置页可能已经关了：对象已析构时 emit 会抛 RuntimeError（线程里无法被
        pytest 捕获，会报未处理线程异常）。这里按"没人收就丢掉"处理。"""
        try:
            signal.emit(payload)
        except RuntimeError:
            pass


class _DownloadSection(QObject):
    """「可下载」区块的数据驱动（后台拉清单 → 换行，远端 ∪ 本地合并视图）。

    **外壳（``SettingsSection("可下载")``）必须是域内容布局的直接块**——设置页
    指南与跳转条的覆盖测试只穿透普通容器层，把外壳藏进自定义 QWidget 里会让
    「可下载」在装配里"消失"（stale 检查实测抓到过）。换行只换块的内容，
    不换它在布局里的位置。
    """

    def __init__(self, urls, layout: QVBoxLayout, content: QWidget, *,
                 on_installed=None):
        super().__init__(content)
        self._layout = layout
        self._content = content
        self._on_installed = on_installed
        self._section = SettingsSection("可下载", [
            _InfoRow(content, "正在拉取角色包列表…", "网络慢或源不可达时不会卡住设置页"),
        ], content)
        layout.addWidget(self._section)
        self._loader = _RegistryLoader(urls, self)
        self._loader.loaded.connect(self._on_loaded)
        self._loader.failed.connect(self._on_failed)
        self._loader.start()

    def _replace(self, title: str, rows) -> None:
        idx = self._layout.indexOf(self._section)
        self._layout.removeWidget(self._section)
        self._section.deleteLater()
        self._section = SettingsSection(title, rows, self._content)
        self._layout.insertWidget(max(0, idx), self._section)

    def _local_install_widgets(self, *, empty: bool = False) -> list:
        """「从本地文件安装…」行（断网/镜像站手动下载的 zip 也能装）。

        联网清单加载失败时这行也必须在——手动安装本来就不依赖清单。
        ``empty`` = 仓库还没发布任何素材包：**只留这一行「从本地安装」**，
        不塞「还没发布素材包」之类的提示（用户口径：「这里应该什么都没有才对，
        只有一个从本地安装才对」）。
        """
        li = _LocalInstaller(self._content, on_installed=self._on_installed,
                             on_changed=self._rerender)
        if empty:
            title = "从本地安装"
            desc = ("还没有已发布的素材包；从本地 zip 文件安装"
                    "（文件名随意，按包内的版本信息定向）")
        else:
            title = "手动下载的素材包"
            desc = "从本地 zip 文件安装（文件名随意，按包内的版本信息定向）"
        return [_InfoRow(self._content, title, desc, control=li.button()), li.status()]

    def _on_loaded(self, entries) -> None:
        if not entries:
            # 「清单里一个包都没有」是**合法状态**（仓库还没发布素材包）：
            # 只有一个从本地安装，既不显示包卡片，也不说成网络故障（R23 追加）。
            self._replace("可下载", self._local_install_widgets(empty=True))
            return
        self._entries = entries
        by_pack: dict = {}
        for pack, part in entries:
            by_pack.setdefault(pack, []).append(part)
        rows = []
        for pack, parts in by_pack.items():
            target = characters_root() / pack.id / pack.folder_name()
            label = _quality_label(pack.canvas)
            if not app_supports(pack.app_min):
                # 不兼容的包**显示但置灰**（终审：不许假装它不存在）
                rows.append(_InfoRow(
                    self._content,
                    f"{label}角色包 · {pack.version}（{pack.canvas[0]}×{pack.canvas[1]}）",
                    f"需要应用 ≥ {pack.app_min} 才能使用，请先升级应用"))
                continue
            active = _is_active(target)
            total = sum(p.bytes for p in parts)
            clips = sum(p.clips for p in parts)
            done = _pack_installed(target, parts)
            badge = (_BADGE_ACTIVE if active
                     else _BADGE_INSTALLED if done
                     else _BADGE_NONE)
            # 卡片标题 = **压缩包名**（用户口径：「名字直接显示拉取到的压缩包的名字」）。
            # 一个包一个下载按钮，分件明细整块去掉。
            title = (parts[0].archive_name() if len(parts) == 1
                     else f"{label}角色包 · {pack.version}")
            bits = [f"共 {_fmt_mb(total)}"]
            if clips:
                bits.append(f"{clips} 段动作")
            bits.append(f"{pack.canvas[0]}×{pack.canvas[1]}")
            if done:
                bits.append("已安装，重启后生效")
            static_hint = " · ".join(bits)
            card = _PackCard(title, badge, static_hint,
                             preview=_preview_pixmap(target), parent=self._content)
            dl = _Downloader(pack, parts, target, self._content,
                             on_installed=self._on_installed,
                             on_changed=self._rerender)
            card.add_action(dl.button())
            dl.progressed.connect(card.set_info)
            dl.progress_value.connect(card.set_progress)
            dl.done.connect(
                lambda text, ok, c=card, s=static_hint: _safe_card_done(c, s, text, ok))
            rows.append(card)
        rows.extend(self._local_install_widgets())
        self._replace("可下载", rows)

    def _rerender(self) -> None:
        """装完后重铺清单行（状态 未安装 → 已安装）。"""
        entries = getattr(self, "_entries", None)
        if entries:
            self._on_loaded(entries)

    def _on_failed(self, message: str) -> None:
        # 说人话（终审：离线不许写成"已是最新"；原始错误进日志，不甩给用户）：
        # 清单加载失败 ≠ 素材坏了——已安装的照常可用，手动安装也不依赖清单。
        logging.getLogger(__name__).info('角色包清单拉取失败: %s', message)
        self._replace("可下载", [
            _InfoRow(self._content, "暂时拉不到素材清单",
                     "网络不通或清单还没发布；已安装的素材不受影响。"),
            *self._local_install_widgets()])


def _installed_part_names(target: Path) -> set[str]:
    """该版本目录里**真正装好**的分件名。

    不只看索引的 parts 列表（终审：删掉一段素材后索引还在，若仍显示"已安装"
    且不给下载按钮，用户就失去了重下修复的入口）——该分件声明的 clip 目录
    有一个不在盘上，就按未安装处理（页面会给下载按钮）。
    """
    try:
        doc = json.loads((target / "character.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return set()
    if not isinstance(doc, dict):
        return set()
    parts = doc.get("parts")
    if not isinstance(parts, list):
        return set()
    clip_parts: dict[str, list[str]] = {}
    clips = doc.get("clips")
    if isinstance(clips, list):
        for clip in clips:
            if not isinstance(clip, dict):
                continue
            part, rel = clip.get("part", "core"), clip.get("dir")
            if isinstance(rel, str):
                clip_parts.setdefault(str(part), []).append(rel)
    out: set[str] = set()
    for part in parts:
        part = str(part)
        dirs = clip_parts.get(part)
        if dirs is None:
            continue                      # 索引里没有这个分件的 clip，按未装
        if all((target / d).is_dir() for d in dirs):
            out.add(part)
    return out


def _pack_installed(target: Path, parts) -> bool:
    """这一套素材是否**已经装好**（决定"已安装"徽标与下载按钮语义）。

    两条路，按清单形态自动选：

    * **整包形态**（清单给了 ``file``）：看安装凭证 ``install-receipt.json`` 的
      ``archive_sha256`` 是否等于这个包的 sha256。**不能按分件名比**——合并包的
      分件名是 ``full``，而 ``character.json`` 的 parts 是 ``core/extra1…``
      （每段 clip 保留原始归属，见 ``scripts/merge_pack_archives.py``），按名比
      会判成未安装，用户被引导重下整个包。
    * **老分件形态**（core/extra1…）：按分件名逐个查（``_installed_part_names``），
      且要求这些分件声明的素材目录都在盘上（删过素材就要能重下修复）。

    整包形态不看目录：安装是事务性的（``install_part`` 失败即整体不落地），
    所以凭证在 = 素材完整；反过来"目录在但凭证不是这个包"必须给下载按钮。
    """
    parts = tuple(parts)
    if not parts:
        return False
    if len(parts) == 1 and parts[0].file:
        # 整包形态**只认安装凭证**：凭证里的 sha256 是"盘上这套素材是哪次下载
        # 装的"的唯一凭据。目录齐不齐不能当判据——换了新包（sha 变了）时目录
        # 当然也齐，那就永远重下不了，用户唯一的修复入口被封死（终审第六轮）。
        return bool(parts[0].sha256) and _receipt_sha(target) == parts[0].sha256
    installed_parts = _installed_part_names(target)
    if not installed_parts:
        return False
    return all(p.name in installed_parts for p in parts)


def _receipt_sha(target: Path) -> str:
    """安装凭证里记的压缩包 sha256（读不到给空串）。"""
    from .pack_download import RECEIPT_NAME
    try:
        doc = json.loads((target / RECEIPT_NAME).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return ""
    if not isinstance(doc, dict):
        return ""
    return str(doc.get("archive_sha256") or "").lower()


class _InfoRow(QWidget):
    """一行普通信息（标题 + 说明 + 可选右侧控件）。

    **不用 SettingRow**：角色包列表/下载不是「持久化设置项」，套 SettingRow 会被
    「每个设置行必须归属某个域」的契约当成漏登记的设置项。
    """

    def __init__(self, parent, title: str, hint: str, *, control: QWidget | None = None):
        super().__init__(parent)
        layout = QVBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(2)
        head = QLabel(title, self)
        head.setObjectName("settingLabel")
        head.setWordWrap(True)
        layout.addWidget(head)
        self._hint_label: QLabel | None = None
        if hint:
            self._hint_label = QLabel(hint, self)
            self._hint_label.setObjectName("settingHint")
            self._hint_label.setWordWrap(True)
            layout.addWidget(self._hint_label)
        if control is not None:
            layout.addWidget(control)



def build_content(dialog=None) -> QWidget:
    """构造「角色与素材」页内容（由设置对话框调用）。"""
    content = QWidget()
    layout = QVBoxLayout(content)
    layout.setContentsMargins(0, 0, 0, 0)
    layout.setSpacing(18)

    def _installed_section() -> SettingsSection:
        packs = installed_packs()
        if packs:
            rows = []
            for p in packs:
                canvas = p.get("canvas") or [0, 0]
                quality = _quality_label(canvas) if canvas and canvas[0] else p["name"]
                seg = p["folder"].split("-")
                version = seg[0]
                variant = f" · {seg[1]}" if len(seg) >= 3 and seg[1] != "base" else ""
                badge = _BADGE_ACTIVE if p.get("active") else _BADGE_INSTALLED
                card = _PackCard(f"{quality}角色包 · {version}{variant}", badge,
                                 f"{p['clips']} 段动画 · 约 {_fmt_mb(p['bytes'])}",
                                 preview=_preview_pixmap(p["path"]), parent=content)
                if not p.get("active"):
                    use = QPushButton("使用这套")
                    use.clicked.connect(
                        lambda _checked=False, path=p["path"], btn=use: _on_use_clicked(path, btn))
                    card.add_action(use)
                rows.append(card)
            return SettingsSection("已安装的角色包", rows, content)
        return SettingsSection("已安装的角色包", [
            _InfoRow(content, "暂无已安装的角色包",
                     "角色素材会装到用户数据目录；下面的「可下载」里可直接安装。"),
        ], content)

    holder: dict = {}

    def _refresh_installed() -> None:
        """装完后重建「已安装」区块（闭环：装完当页就能点「使用这套」，
        不用关掉设置页重开——终审第七轮）。"""
        old = holder.get("section")
        idx = layout.indexOf(old) if old is not None else 0
        if old is not None:
            layout.removeWidget(old)
            old.deleteLater()
        holder["section"] = _installed_section()
        layout.insertWidget(max(0, idx), holder["section"])

    holder["section"] = _installed_section()
    layout.addWidget(holder["section"])

    # 后台拉取官方清单（jsdelivr 镜像组）：绝不在 GUI 线程联网（终审 B12）。
    # 清单不内置——发新素材包不需要用户更新应用。
    _DownloadSection(registry_urls(), layout, content, on_installed=_refresh_installed)

    layout.addStretch(1)
    content.setProperty("contentMaxWidth", 720)
    return content

