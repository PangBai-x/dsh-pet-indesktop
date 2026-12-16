# -*- coding: utf-8 -*-
"""「角色与素材」页（`pet/character_packs_page.py`）的回归测试。"""
from __future__ import annotations

import json
from pathlib import Path

import pytest

from pet import character_packs_page as page

# 本文件直接测注册表出口 ``_fetch_registry_text``，需要真函数——conftest 对其余用例
# 一律把它换成「立即失败」。这里不出网：各用例自己把更底层的 ``trusted_urlopen`` 打桩。
pytestmark = pytest.mark.real_pack_registry


def _write_pack(root: Path, cid: str, folder: str, *, clips=3, broken=False) -> Path:
    d = root / cid / folder
    d.mkdir(parents=True)
    if broken:
        (d / "character.json").write_text("{ not json", encoding="utf-8")
        return d
    doc = {
        "schema": 1, "id": cid, "name": "深深", "canvas": [640, 360], "fps": 24.0,
        "pipeline": "unblend-white-v6", "format": "lossless-frame-v1",
        "parts": ["core"],
        "clips": [{"name": f"c{i}", "category": "idle", "dir": f"anim/idle/c{i}",
                   "frames": 4, "key_every": 12, "part": "core",
                   "content_sha": "a" * 64, "bytes": 1000} for i in range(clips)],
    }
    (d / "character.json").write_text(json.dumps(doc, ensure_ascii=False), encoding="utf-8")
    return d


def test_registry_urls_point_at_our_repo():
    """清单跟**我们自己的**仓库走（素材包由我们发布，R23 / 2026-12-15）。

    原来指上游：上游清单里是分件形态（core/extra1…），继续跟它走会让用户装回
    旧的分件发行，而且新合并包永远发现不了。
    """
    from pet import updater

    urls = page.registry_urls()
    assert urls, "默认清单地址不能为空"
    for url in urls:
        assert updater.UPDATE_REPO in url, f"清单地址该指本仓库: {url}"
        assert updater.REPO not in url or updater.REPO == updater.UPDATE_REPO, \
            f"清单地址不该再指上游: {url}"
    assert any(url.endswith("packs-index.json") for url in urls)


def test_registry_env_override_still_wins(monkeypatch):
    monkeypatch.setenv(page.ENV_REGISTRY, "https://cdn.jsdelivr.net/custom/index.json")
    assert page.registry_urls() == ["https://cdn.jsdelivr.net/custom/index.json"]


def test_pack_installed_recognises_merged_archive(tmp_path):
    """整包装完后必须判「已安装」——**不能**靠分件名比。

    合并包的清单分件名是 ``full``，但装出来的 ``character.json`` 里 parts 是
    ``core/extra1…``（每段 clip 保留原始归属，见 ``scripts/merge_pack_archives.py``）。
    按分件名比会判成未安装，用户就被引导再下 1.4GB。
    """
    import json as _json

    from pet import pack_download as pd

    target = tmp_path / "shenshen" / "2.0.0-base-640x360"
    for i in range(3):
        (target / "anim" / "idle" / f"c{i}").mkdir(parents=True)
    (target / "character.json").write_text(_json.dumps({
        "schema": 1, "id": "shenshen", "canvas": [640, 360], "fps": 24.0,
        "pipeline": "white-v6", "format": "lossless-frame-v1",
        "parts": ["core", "extra1"],
        "clips": [{"name": f"c{i}", "category": "idle", "dir": f"anim/idle/c{i}",
                   "frames": 2, "key_every": 12, "part": "core" if i == 0 else "extra1",
                   "content_sha": "a" * 64, "bytes": 10} for i in range(3)],
    }, ensure_ascii=False), encoding="utf-8")
    sha = "b" * 64
    (target / pd.RECEIPT_NAME).write_text(_json.dumps(
        {"part": "shenshen-2.0.0-base-640x360.full",
         "archive": "shenshen-2.0.0-base-640x360.full.zip",
         "archive_sha256": sha, "clips": 3}), encoding="utf-8")

    full = pd.Part(name="full", urls=("https://cdn.jsdelivr.net/x",),
                   bytes=100, sha256=sha, clips=3,
                   file="shenshen-2.0.0-base-640x360.full.zip")
    assert page._pack_installed(target, (full,)) is True

    # 换了一个包（sha 不同）就不是"已安装"——不能只看目录在不在
    other = pd.Part(name="full", urls=("https://cdn.jsdelivr.net/x",),
                    bytes=100, sha256="c" * 64, clips=3,
                    file="shenshen-2.0.0-base-640x360.full.zip")
    assert page._pack_installed(target, (other,)) is False


def test_pack_installed_falls_back_to_part_names(tmp_path):
    """老清单（无 file/clips、多分件）仍按分件名判断，不许因新逻辑失效。"""
    import json as _json

    target = tmp_path / "pack"
    (target / "anim" / "idle" / "c").mkdir(parents=True)
    (target / "character.json").write_text(_json.dumps({
        "schema": 1, "id": "shenshen", "canvas": [640, 360], "fps": 24.0,
        "pipeline": "white-v6", "format": "lossless-frame-v1",
        "parts": ["core"],
        "clips": [{"name": "c", "category": "idle", "dir": "anim/idle/c",
                   "frames": 2, "key_every": 12, "part": "core",
                   "content_sha": "a" * 64, "bytes": 10}],
    }, ensure_ascii=False), encoding="utf-8")

    from pet import pack_download as pd

    core = pd.Part(name="core", urls=("https://cdn.jsdelivr.net/x",),
                   bytes=10, sha256="a" * 64)
    extra = pd.Part(name="extra1", urls=("https://cdn.jsdelivr.net/x",),
                    bytes=10, sha256="b" * 64)
    assert page._pack_installed(target, (core,)) is True
    assert page._pack_installed(target, (core, extra)) is False


def test_installed_packs_empty(tmp_path):
    assert page.installed_packs(tmp_path) == []


def test_installed_packs_reads_summary(tmp_path):
    _write_pack(tmp_path, "shenshen", "2.0.0-base-640x360", clips=3)
    rows = page.installed_packs(tmp_path)
    assert len(rows) == 1
    r = rows[0]
    assert r["id"] == "shenshen"
    assert r["name"] == "深深"
    assert r["canvas"] == [640, 360]
    assert r["clips"] == 3
    assert r["parts"] == {"core": 3}
    assert r["bytes"] == 3000


def test_installed_packs_skips_broken_index(tmp_path):
    _write_pack(tmp_path, "shenshen", "1.0.0-base-640x360", broken=True)
    _write_pack(tmp_path, "other", "1.0.0-base-640x360", clips=2)
    rows = page.installed_packs(tmp_path)
    assert [r["id"] for r in rows] == ["other"], "坏包只跳过自己，不掀翻列表"


def test_installed_packs_sorts_by_id_then_folder(tmp_path):
    _write_pack(tmp_path, "b", "2.0.0-base-640x360")
    _write_pack(tmp_path, "a", "3.0.0-base-640x360")
    _write_pack(tmp_path, "a", "1.0.0-base-640x360")
    assert [(r["id"], r["folder"]) for r in page.installed_packs(tmp_path)] == [
        ("a", "1.0.0-base-640x360"), ("a", "3.0.0-base-640x360"),
        ("b", "2.0.0-base-640x360")]


def test_characters_root_env_override(tmp_path, monkeypatch):
    monkeypatch.setenv("PET_PACK_DIR", str(tmp_path))
    assert page.characters_root() == tmp_path


@pytest.fixture()
def qapp():
    from PySide6.QtWidgets import QApplication
    app = QApplication.instance() or QApplication([])
    return app


def test_build_content_without_registry_shows_hint(tmp_path, monkeypatch, qapp):
    """默认清单地址始终存在（jsdelivr 镜像组），页面先显示后台拉取占位，不许空白。"""
    monkeypatch.setenv("PET_PACK_DIR", str(tmp_path))
    monkeypatch.delenv("PET_PACK_REGISTRY", raising=False)
    _write_pack(tmp_path, "shenshen", "2.0.0-base-640x360")
    from PySide6.QtWidgets import QLabel

    w = page.build_content(None)
    try:
        texts = [lb.text() for lb in w.findChildren(QLabel)]
        # 文案按用户视角写（不含 JSON/环境变量名这类实现术语，见设置页文案检查）
        assert any("正在拉取角色包列表" in t for t in texts), texts[:10]
    finally:
        w.deleteLater()
        qapp.processEvents()


def test_registry_fetch_is_size_capped(monkeypatch):
    """注册表拉取必须有体积上限（终审 B12：无上限 read 会被坏源拖死）。"""
    import io

    from pet import character_packs_page as page
    from pet import pack_download as pd

    ok_url = "https://cdn.jsdelivr.net/gh/x/y@main/packs-index.json"

    class _Resp:
        def __init__(self, body):
            self._body = body

        def read(self, n=None):
            return self._body if n is None else self._body[:n]

        def __enter__(self):
            return self

        def __exit__(self, *exc):
            return False

    big = b"{" + b"0" * (page.MAX_REGISTRY_BYTES + 10)
    monkeypatch.setattr(pd, "trusted_urlopen", lambda *a, **k: _Resp(big))
    try:
        page._fetch_registry_text(ok_url)
    except ValueError as exc:
        assert "上限" in str(exc)
    else:
        raise AssertionError("超限的注册表必须被拒")

    monkeypatch.setattr(pd, "trusted_urlopen", lambda *a, **k: _Resp(b'{"schema": 1, "packs": []}'))
    assert page._fetch_registry_text(ok_url).startswith("{")


def test_registry_fetch_rejects_untrusted_url():
    """清单是整个信任链的根：非 https / 非白名单主机的地址不许 urlopen（终审）。"""
    from pet import character_packs_page as page

    for bad in ("https://example.invalid/reg.json", "http://cdn.jsdelivr.net/x"):
        try:
            page._fetch_registry_text(bad)
        except ValueError as exc:
            assert "白名单" in str(exc)
        else:
            raise AssertionError(f"不可信地址必须被拒: {bad}")


def test_build_content_never_blocks_gui_on_registry(monkeypatch):
    """构造设置页不许同步联网（终审 B12）：慢源只能影响"可下载"区块。"""
    import time

    from pet import character_packs_page as page

    monkeypatch.setenv(page.ENV_REGISTRY, "https://example.invalid/reg.json")

    def slow(url):
        time.sleep(1.5)
        return []

    monkeypatch.setattr(page, "_registry_parts", slow)
    started = time.perf_counter()
    widget = page.build_content(None)
    elapsed = time.perf_counter() - started
    assert elapsed < 0.5, f"构造时被网络阻塞了 {elapsed:.2f}s"
    widget.deleteLater()


def test_use_pack_activates_restart_scoped(tmp_path, monkeypatch):
    """「使用这套」= 写 active.json（重启后生效，无跨进程通知）；core 不闭环的版本被拒。"""
    from pet import character_pack as cp
    from pet import character_packs_page as page

    chars = tmp_path / "chars"
    good = chars / "shenshen" / "1.0.0-base-640x360"
    # core 闭包五类各一段（激活闸门要求必需动作闭包）
    clips = []
    for name, cat in (("待机", "idle"), ("走路", "move"), ("转身", "turn"),
                      ("点击", "click"), ("拖拽", "drag")):
        d = good / "anim" / cat / name
        d.mkdir(parents=True)
        (d / "f_0001.webp").write_bytes(b"x")
        (d / "meta.json").write_text(
            __import__('json').dumps({'fps': 24.0, 'frames': 1, 'content_sha': 'a' * 64,
                                      'encoder': __import__('pet.frameseq_provision', fromlist=['x']).ENCODER_DESC}),
            encoding="utf-8")
        clips.append({"name": name, "category": cat, "dir": f"anim/{cat}/{name}",
                      "frames": 1, "key_every": 12, "part": "core",
                      "content_sha": "a" * 64, "bytes": 1})
    (good / "character.json").write_text(json.dumps({
        "schema": 1, "id": "shenshen", "name": "深深", "canvas": [640, 360],
        "fps": 24.0, "pipeline": "unblend-white-v6", "format": "lossless-frame-v1",
        "parts": ["core"], "clips": clips}, ensure_ascii=False), encoding="utf-8")

    assert page.use_pack(good) is True, "完整包应可激活"
    assert (good.parent / "active.json").is_file(), "指针必须写出来"

    bad = chars / "shenshen" / "2.0.0-base-640x360"
    bd = bad / "anim" / "random" / "新段"
    bd.mkdir(parents=True)
    (bd / "f_0001.webp").write_bytes(b"x")
    (bd / "meta.json").write_text('{"fps": 24.0, "frames": 1}', encoding="utf-8")
    (bad / "character.json").write_text(json.dumps({
        "schema": 1, "id": "shenshen", "name": "深深", "canvas": [640, 360],
        "fps": 24.0, "pipeline": "unblend-white-v6", "format": "lossless-frame-v1",
        "parts": ["extra"],
        "clips": [{"name": "新段", "category": "random", "dir": "anim/random/新段",
                   "frames": 1, "key_every": 12, "part": "extra",
                   "content_sha": "e" * 64, "bytes": 1}]}, ensure_ascii=False), encoding="utf-8")
    assert page.use_pack(bad) is False, "只装 extra 的版本不许被激活"


def test_installed_packs_marks_active_one(tmp_path):
    """列表要能指出"当前使用"的那套——由 active.json 指针决定，不是版本号。"""
    import json as _json

    from pet import character_pack as cp
    from pet import character_packs_page as page

    root = tmp_path / "characters"
    for ver, name in (("1.0.0-base-640x360", "旧"), ("2.0.0-base-640x360", "新")):
        # core 闭包五类各一段（激活闸门要求必需动作闭包）
        clips = []
        for cname, cat in (("待机", "idle"), ("走路", "move"), ("转身", "turn"),
                           ("点击", "click"), ("拖拽", "drag")):
            d = root / "shenshen" / ver / "anim" / cat / cname
            d.mkdir(parents=True)
            (d / "f_0001.webp").write_bytes(b"x")
            (d / "meta.json").write_text(_json.dumps(
                {"fps": 24.0, "frames": 1, "content_sha": "a" * 64,
                 "encoder": __import__('pet.frameseq_provision', fromlist=['x']).ENCODER_DESC}),
                encoding="utf-8")
            clips.append({"name": cname, "category": cat, "dir": f"anim/{cat}/{cname}",
                          "frames": 1, "key_every": 12, "part": "core",
                          "content_sha": "a" * 64, "bytes": 1})
        (root / "shenshen" / ver / "character.json").write_text(_json.dumps({
            "schema": 1, "id": "shenshen", "name": name, "canvas": [640, 360],
            "fps": 24.0, "pipeline": "unblend-white-v6",
            "format": "lossless-frame-v1", "parts": ["core"],
            "clips": clips}), encoding="utf-8")

    rows = page.installed_packs(root)
    assert all(r["active"] is False for r in rows), "没有指针时谁都不是活动包"
    assert cp.set_active(root / "shenshen" / "1.0.0-base-640x360") is True
    rows = page.installed_packs(root)
    active = [r["folder"] for r in rows if r["active"]]
    assert active == ["1.0.0-base-640x360"], "活动包应是指针指向的旧版本，不是最高版"


def test_download_section_shows_archive_name_and_one_button(tmp_path, monkeypatch, qapp):
    """下载页形态：**卡片标题就是压缩包名**，一个包一个下载按钮，没有分件明细。

    用户口径：「桌宠里可下载素材包名字直接显示拉取到的压缩包的名字，不用分一键
    下载全部和逐个下载了」——合并包上架后，分件（core/extra1…）对用户不再有意义。
    """
    from pet import character_packs_page as page
    from pet import pack_download as pd

    monkeypatch.setenv("PET_PACK_DIR", str(tmp_path))
    archive = "shenshen-2.0.0-base-640x360.full.zip"
    pack = pd.Pack(id="shenshen", name="深深", variant="base", version="2.0.0",
                   canvas=(640, 360), pipeline="unblend-white-v6",
                   format="lossless-frame-v1", app_min="0",
                   parts=(pd.Part(name="full", urls=("https://cdn.jsdelivr.net/x",),
                                  bytes=1024 * 1024 * 1400, sha256="a" * 64,
                                  file=archive, clips=106),))
    from PySide6.QtCore import QObject

    w = page.build_content(None)
    try:
        section = next(c for c in w.findChildren(QObject) if isinstance(c, page._DownloadSection))
        section._on_loaded([(pack, pack.parts[0])])
        qapp.processEvents()
        from PySide6.QtWidgets import QLabel, QPushButton
        texts = [lb.text() for lb in w.findChildren(QLabel)]
        assert any(archive in t for t in texts), f"卡片标题要显示压缩包名: {texts[:8]}"
        # 旧形态的两样东西必须消失（用户明确说「不用分」）
        from pet.settings_widgets import CollapsibleGroup
        groups = w.findChildren(CollapsibleGroup)
        assert not any(g.toggle.text().startswith("分件明细") for g in groups), [
            g.toggle.text() for g in groups]
        buttons = [b.text() for b in w.findChildren(QPushButton)]
        assert not any("一键下载全部" in b for b in buttons), buttons[:8]
        download_buttons = [b for b in buttons if "下载" in b]
        assert len(download_buttons) == 1, f"一个包只该有一个下载按钮: {buttons}"
        # 离线分支同样不许崩
        section._on_failed("boom")
        qapp.processEvents()
        texts = [lb.text() for lb in w.findChildren(QLabel)]
        assert any("暂时拉不到素材清单" in t for t in texts), texts[:8]
    finally:
        w.deleteLater()
        qapp.processEvents()


def test_download_section_empty_registry_shows_only_local_install(tmp_path, monkeypatch, qapp):
    """清单是合法的空（仓库还没发布素材包）→ 可下载里**只有一个从本地安装**。

    用户口径：「咱们现在仓库没有发布任何素材包，所以这里应该什么都没有才对，
    只有一个从本地安装才对」。改前 ``packs: []`` 被 ``parse_registry`` 当错误抛，
    页面显示「暂时拉不到素材清单 / 网络不通或清单还没发布」——把「我们还没上架」
    说成了「你网络坏了」；再往后改成「还没发布素材包」提示 + 本地安装两行，
    仍不是「只有从本地安装」。
    """
    from pet import character_packs_page as page

    monkeypatch.setenv("PET_PACK_DIR", str(tmp_path))
    from PySide6.QtCore import QObject
    from PySide6.QtWidgets import QLabel, QPushButton

    w = page.build_content(None)
    try:
        section = next(c for c in w.findChildren(QObject)
                       if isinstance(c, page._DownloadSection))
        section._on_loaded([])
        qapp.processEvents()
        texts = [lb.text() for lb in w.findChildren(QLabel)]
        buttons = [b.text() for b in w.findChildren(QPushButton)]
        assert any("从本地文件安装" in b for b in buttons), buttons[:10]
        assert not w.findChildren(page._PackCard), "空清单不应出现任何素材包卡片"
        assert not any("标清角色包" in t for t in texts), texts[:10]
        assert not any("暂时拉不到" in t for t in texts), texts[:10]
        assert not any("还没发布" in t for t in texts), texts[:10]
        assert not any("下载（" in b for b in buttons), buttons[:10]
    finally:
        w.deleteLater()
        qapp.processEvents()


def test_download_card_title_shows_archive_name_verbatim(tmp_path, monkeypatch, qapp):
    """卡片标题 = 清单里的压缩包名**原样**（中文/空格不许被洗或加前后缀）。"""
    from pet import character_packs_page as page
    from pet import pack_download as pd
    from PySide6.QtCore import QObject
    from PySide6.QtWidgets import QLabel

    monkeypatch.setenv("PET_PACK_DIR", str(tmp_path))
    archive = "鲸鱼娘女仆标清2.0.zip"
    pack = pd.Pack(id="shenshen", name="深深", variant="base", version="2.0.0",
                   canvas=(640, 360), pipeline="unblend-white-v6",
                   format="lossless-frame-v1", app_min="0",
                   parts=(pd.Part(name="full", urls=("https://cdn.jsdelivr.net/x",),
                                  bytes=1024, sha256="a" * 64,
                                  file=archive, clips=106),))
    w = page.build_content(None)
    try:
        section = next(c for c in w.findChildren(QObject)
                       if isinstance(c, page._DownloadSection))
        section._on_loaded([(pack, pack.parts[0])])
        qapp.processEvents()
        texts = [lb.text() for lb in w.findChildren(QLabel)]
        assert archive in texts, f"标题必须逐字等于压缩包名: {texts[:10]}"
    finally:
        w.deleteLater()
        qapp.processEvents()


def test_installed_part_names_requires_clips_on_disk(tmp_path):
    """索引 parts 还在、素材目录被删 → 按未安装处理（重下入口不许被封死，六轮）。"""
    import json as _json

    from pet import character_packs_page as page

    target = tmp_path / "pack"
    d = target / "anim" / "idle" / "c"
    d.mkdir(parents=True)
    (target / "character.json").write_text(_json.dumps({
        "schema": 1, "id": "shenshen", "canvas": [640, 360], "fps": 24.0,
        "pipeline": "unblend-white-v6", "format": "lossless-frame-v1",
        "parts": ["core"],
        "clips": [{"name": "c", "category": "idle", "dir": "anim/idle/c",
                   "frames": 1, "part": "core", "content_sha": "a" * 64}]}),
        encoding="utf-8")
    assert page._installed_part_names(target) == {"core"}
    import shutil
    shutil.rmtree(d)
    assert page._installed_part_names(target) == set(), "缺素材不许再显示已安装"


def test_parse_part_filename():
    from pet.character_packs_page import _parse_part_filename
    from pathlib import Path as _P

    assert _parse_part_filename(_P("shenshen-2.0.0-base-640x360.extra3.zip")) == \
        ("shenshen", "2.0.0-base-640x360")
    assert _parse_part_filename(_P("shenshen-3.1.0-winter-1280x720.core.zip")) == \
        ("shenshen", "3.1.0-winter-1280x720")
    for bad in ("random.zip", "shenshen.zip", "a-b-c.zip.part",
                "shenshen-2.0.0-base-640x360.extra3.zip.bak"):
        assert _parse_part_filename(_P(bad)) is None, bad


def _zip_with_identity(tmp_path: Path, name: str, *, cid="shenshen",
                       version="2.0.0", variant="base", canvas=(640, 360)):
    """造一个只有 part.json 的最小包（本地安装只按包内身份定向，不解帧）。

    ``version=None`` 模拟**老包**（part.json 里没有 version/variant）。
    """
    import zipfile
    doc = {
        "schema": 1, "id": cid, "name": "深深", "canvas": list(canvas),
        "fps": 24.0, "pipeline": "unblend-white-v6",
        "format": "lossless-frame-v1", "parts": ["core"], "clips": [],
    }
    if version is not None:
        doc["version"] = version
        doc["variant"] = variant
    p = tmp_path / name
    with zipfile.ZipFile(p, "w") as zf:
        zf.writestr("part.json", json.dumps(doc, ensure_ascii=False))
    return p


def test_archive_identity_reads_part_json_not_filename(tmp_path):
    """包的身份取自**包内 part.json**：文件名可以叫任何名字（含中文）。

    用户口径：「如果改成鲸鱼娘女仆标清2.0.zip，那可下载里应该也是这个名字」。
    按文件名正则认身份的老做法，中文名会被直接拒装（"文件名需为 … 格式"）。
    """
    arc = _zip_with_identity(tmp_path, "鲸鱼娘女仆标清2.0.zip")
    assert page.archive_identity(arc) == {
        "id": "shenshen", "version": "2.0.0", "variant": "base",
        "canvas": (640, 360)}


def test_archive_identity_falls_back_to_filename_for_old_packs(tmp_path):
    """老包（part.json 里没有 version/variant）退回文件名解析——向后兼容。"""
    arc = _zip_with_identity(tmp_path, "shenshen-2.0.0-base-640x360.core.zip",
                             version=None)
    assert page.archive_identity(arc) == {
        "id": "shenshen", "version": "2.0.0", "variant": "base",
        "canvas": (640, 360)}


def test_archive_identity_rejects_unidentifiable(tmp_path):
    """既没 version/variant、文件名也不是发布约定 → 拒（猜错的目录名只会装坏）。"""
    assert page.archive_identity(
        _zip_with_identity(tmp_path, "随便起的名字.zip", version=None)) is None
    bad = _zip_with_identity(tmp_path, "鲸鱼娘.zip", cid=".." + chr(92) + "evil")
    assert page.archive_identity(bad) is None, "id 带路径必须拒"
    # 文件名与包内身份打架（角色 id / 画布对不上）→ 不猜
    clash = _zip_with_identity(tmp_path, "otherid-2.0.0-base-640x360.core.zip",
                               version=None)
    assert page.archive_identity(clash) is None


def test_registry_falls_through_on_structurally_invalid_json(monkeypatch):
    """第一个源返回合法 JSON 但清单结构不合法 → 必须继续试下一个源（P2）。"""
    from pet import character_packs_page as page

    calls = []

    def fake_fetch(url):
        calls.append(url)
        if "bad" in url:
            return '{"schema": 99, "packs": []}'          # 合法 JSON，结构不合法
        return json.dumps({"schema": 1, "packs": [{
            "id": "shenshen", "variant": "base", "version": "2.0.0",
            "canvas": [640, 360], "pipeline": "unblend-white-v6",
            "format": "lossless-frame-v1",
            "parts": [{"name": "core", "urls": ["https://cdn.jsdelivr.net/x"],
                       "bytes": 10, "sha256": "a" * 64}]}]})

    monkeypatch.setattr(page, "_fetch_registry_text", fake_fetch)
    out = page._registry_parts(["https://cdn.jsdelivr.net/bad",
                                "https://cdn.jsdelivr.net/good"])
    assert len(out) == 1, "好源必须被用到"
    assert len(calls) == 2, "结构不合法不许就此放弃镜像组"
