# -*- coding: utf-8 -*-
"""检查更新模块测试。"""

import json
import os
import re
from types import SimpleNamespace

from pet import updater


def _ns_shim(real, **overrides):
    """模块命名空间垫片：显式给出的成员覆盖，其余全部转发给真模块。

    用法是 ``monkeypatch.setattr(updater, 'os', _ns_shim(os, name='nt'))``——只换
    **被测模块里那个名字的绑定**。若写成 ``setattr(updater.os, 'name', …)``，改的
    其实是**全局** os 模块：pathlib 的平台分派只看全局 ``os.name``，窗口期里 pytest
    生成失败报告时会抛 ``NotImplementedError: cannot instantiate …Path``，整场
    INTERNALERROR。转发而不是只给 ``name``，是因为同一窗口里被测模块的其它 ``os``
    成员（``PathLike`` / ``environ`` …）仍要能用。
    """
    class _Shim(SimpleNamespace):
        def __getattr__(self, item):
            return getattr(real, item)

    return _Shim(**overrides)


def test_version_parts_and_is_newer():
    assert updater.version_parts("v3.0.1") == [3, 0, 1]
    assert updater.version_parts("3.0.0") == [3, 0, 0]
    assert updater.version_parts("v10.2") > updater.version_parts("v9.9.9")
    assert updater.version_parts("v3.0.0-beta") == [3, 0, 0]
    assert updater.is_newer("v3.0.1", "3.0.0") is True
    assert updater.is_newer("v3.0.0", "3.0.0") is False
    assert updater.is_newer("v2.9", "3.0.0") is False


def test_app_version_is_three_plain_decimal_segments():
    """版本号写法（2026-12-14 用户裁定）：``4.4.<fork 序号>``，三段十进制整数。

    旧写法 ``4.4.0-whale.N`` 把 fork 序号挂在后缀里，``version_parts`` 读出来是
    [4, 4, 0, N]——对外比较时第三段一直是 0。序号进了第三段之后每段独立按十进制
    比大小：4.4.99 后面是 4.4.100，不需要「满 100 进一」。
    """
    from pet import __version__

    assert re.fullmatch(r"\d+\.\d+\.\d+", __version__), __version__
    assert updater.APP_VERSION == __version__
    assert len(updater.version_parts(__version__)) == 3
    # 装着旧写法的构建照样能被更新：4.4.49 > 4.4.0-whale.49，反过来不成立
    assert updater.is_newer(__version__, "4.4.0-whale.49") is True
    assert updater.is_newer("4.4.0-whale.49", __version__) is False
    # 上游停在 4.4.0：不算「有新版本」
    assert updater.is_newer("v4.4.0", __version__) is False
    # 每段独立、不进位：100 就排在 99 后面
    assert updater.is_newer("4.4.100", "4.4.99") is True


def test_latest_release_parses_github_api(monkeypatch):
    import io

    def fake_ok(*args, **kwargs):
        body = json.dumps({
            "tag_name": "v3.0.1",
            "html_url": "https://github.com/x/releases",
            "body": "release notes",
            "assets": [
                {"name": "a-setup.exe", "browser_download_url": "https://dl/a-setup.exe"},
            ],
        }).encode()
        return io.BytesIO(body)

    monkeypatch.setattr(updater, "trusted_urlopen", fake_ok)
    release = updater.latest_release()
    assert release["version"] == "3.0.1"  # v 前缀被剥离
    assert release["notes"] == "release notes"
    assert release["assets"]["a-setup.exe"] == "https://dl/a-setup.exe"


def test_latest_release_falls_back_to_update_json(monkeypatch):
    """GitHub API 不可达时回退 jsDelivr 上的 update.json。"""
    import io
    import urllib.error

    calls = []

    def fake_urlopen(request, *args, **kwargs):
        url = request.full_url if hasattr(request, "full_url") else str(request)
        calls.append(url)
        if url == updater.RELEASE_API:
            raise urllib.error.URLError("blocked")
        # update.json 镜像
        body = json.dumps({
            "version": "3.0.1",
            "html_url": "https://github.com/x/releases",
            "notes": "cdn notes",
            "assets": {"a-setup.exe": "https://cdn/a-setup.exe"},
        }).encode()
        return io.BytesIO(body)

    monkeypatch.setattr(updater, "trusted_urlopen", fake_urlopen)
    release = updater.latest_release()
    assert release is not None
    assert release["version"] == "3.0.1"
    assert release["notes"] == "cdn notes"
    assert release["assets"]["a-setup.exe"] == "https://cdn/a-setup.exe"
    assert updater.RELEASE_API in calls[0]
    assert calls[0] == updater.RELEASE_API


def test_latest_release_all_sources_fail(monkeypatch):
    import urllib.error

    def fake_fail(*args, **kwargs):
        raise urllib.error.URLError("boom")

    monkeypatch.setattr(updater, "trusted_urlopen", fake_fail)
    assert updater.latest_release() is None


def test_update_check_targets_the_fork_repo():
    """检查更新查 fork 自己的发布页（2026-12-14 用户裁定）——查上游的话，上游一发新版
    桌宠就会被提示「有新版本」，装上去等于把 fork 换回上游。"""
    assert updater.UPDATE_REPO == "PangBai-x/dsh-pet-indesktop"
    assert updater.UPDATE_REPO_URL == "https://github.com/PangBai-x/dsh-pet-indesktop"
    assert updater.RELEASE_API == (
        "https://api.github.com/repos/PangBai-x/dsh-pet-indesktop/releases/latest"
    )
    assert updater._UPDATE_JSON_URLS and all(
        "/PangBai-x/dsh-pet-indesktop@main/update.json" in url for url in updater._UPDATE_JSON_URLS
    )
    # 4.4.77：运行时不再持有上游仓库地址（菜单/清单/素材都改本仓库）。
    # 原作者署名留在设置页，不经过更新器。
    assert not hasattr(updater, "REPO")
    assert not hasattr(updater, "REPO_URL")


def test_release_page_url_never_returns_upstream():
    """下载页最后一跳归属校验：只有本仓库 https 路径放行（4.4.77）。"""
    ours = updater.UPDATE_REPO_URL
    tag_page = f"{ours}/releases/tag/v4.4.72"
    assert updater.release_page_url({"html_url": tag_page}) == tag_page
    assert updater.release_page_url(None) == ours
    for bad in (
        "https://github.com/MerZlin/dsh-pet-indesktop/releases/tag/v4.4.0",  # 旧兜底清单里的上游发布页
        f"{ours}.evil.com/releases",  # 后缀伪装
        f"http://{updater.UPDATE_REPO}/releases",  # 非 https
        "https://github.com/someone-else/dsh-pet-indesktop/releases",
    ):
        assert updater.release_page_url({"html_url": bad}) == ours


def test_static_update_manifest_points_to_the_fork_repo():
    """CDN 兜底清单（存在时）不能把用户带回上游 v4.4.0。

    2026-12-22：旧 Releases 已撤回删除、新 Release 尚未发布，`update.json`
    暂时移除（GitHub API 与三个 CDN 都回 404 → 更新页据实提示「还没有发布过版本」）；
    下次发版恢复该文件后，这里继续守住归属、完整性字段与 Windows 安装包。
    """
    from pathlib import Path

    manifest = Path(__file__).resolve().parents[1] / "update.json"
    if not manifest.exists():
        return
    raw = manifest.read_text(encoding="utf-8")
    assert "MerZlin/dsh-pet-indesktop" not in raw
    data = json.loads(raw)
    assert data["html_url"].startswith(updater.UPDATE_REPO_URL + "/")
    assert updater.release_page_url(data) == data["html_url"]
    assert data["assets"], "静态兜底清单不能空"
    for name, item in data["assets"].items():
        assert item["fileName"] == name
        assert item["urls"] and all(updater._trusted_https_url(url) for url in item["urls"]), name
        assert all(f"/{updater.UPDATE_REPO}/" in url for url in item["urls"]), name
        assert str(item["size"]).isdigit() and item["sha256"], name
    # 自动安装真正会挑的安装包必须也在兜底清单里，且带完整性校验
    # （不调用 select_windows_installer：它在非 Windows 上按设计返回 None）
    asset = data["assets"]["dsh-pet-standalone-setup.exe"]
    assert asset["sha256"] and str(asset["size"]).isdigit()


def test_trusted_github_urls_cover_our_repo_only():
    """github.com 上只放行本仓库：更新安装包与角色包素材都从自己的发布页拿。"""
    ours = "https://github.com/PangBai-x/dsh-pet-indesktop/releases/download/v4.4.50/setup.exe"
    pack = "https://github.com/PangBai-x/dsh-pet-indesktop/releases/download/assets-v1/core.zip"
    upstream = "https://github.com/MerZlin/dsh-pet-indesktop/releases/download/assets-v1/core.zip"
    stranger = "https://github.com/someone-else/dsh-pet-indesktop/releases/download/setup.exe"
    assert updater._trusted_https_url(ours) is True
    assert updater._trusted_https_url(pack) is True
    assert updater._trusted_https_url(upstream) is False
    assert updater._trusted_https_url(stranger) is False
    assert updater._trusted_https_url("http://github.com/PangBai-x/dsh-pet-indesktop/x.exe") is False


def _http_error(status, url):
    import urllib.error

    return urllib.error.HTTPError(url, status, "x", {}, None)


def test_latest_release_says_so_when_the_source_answers_not_found(monkeypatch):
    """拿不到发布信息时要分清原因（红线 7）：更新源明确回 404 = 仓库私有 / 没发布，
    不是网络问题。两种现场都盖住——API 直接 404；API 被限流（403）而 CDN 副本 404。"""
    import pytest

    def fake(request, *args, **kwargs):
        url = request.full_url if hasattr(request, "full_url") else str(request)
        raise _http_error(api_status if url == updater.RELEASE_API else 404, url)

    for api_status in (404, 403):
        monkeypatch.setattr(updater, "trusted_urlopen", fake)
        with pytest.raises(updater.UpdateSourceUnavailable, match="私有"):
            updater.latest_release()


def test_latest_release_prefers_a_manifest_over_api_not_found(monkeypatch):
    """API 回 404 但 CDN 上有清单：照常返回清单，不报「拿不到」；缺页面地址时补自己的仓库。"""
    import io

    def fake(request, *args, **kwargs):
        url = request.full_url if hasattr(request, "full_url") else str(request)
        if url == updater.RELEASE_API:
            raise _http_error(404, url)
        return io.BytesIO(json.dumps({"version": "4.4.60", "assets": {}}).encode())

    monkeypatch.setattr(updater, "trusted_urlopen", fake)
    release = updater.latest_release()
    assert release["version"] == "4.4.60"
    assert release["html_url"] == updater.UPDATE_REPO_URL


def test_config_persists_auto_hide(tmp_path):
    """全屏自动隐藏开关必须能持久化（回归：_load 白名单漏键）。"""
    from pet.config import Config

    cfg = Config(tmp_path)
    assert cfg.get("auto_hide_fullscreen", True) is True  # 默认开启
    cfg.set("auto_hide_fullscreen", False)
    cfg.save()

    reloaded = Config(tmp_path)
    assert reloaded.get("auto_hide_fullscreen", True) is False


def test_config_persists_click_behavior_keys(tmp_path):
    """点击行为（自言自语）与音效开关持久化。

    两键都是**每宠键**：真值在 ``config-slot-0.json``，生产里由 slot0 的路由视图读写。
    ``click_show_balance`` 随 D51 余额能力退役（已从配置白名单移除），不再参与。
    """
    from pet.config import Config
    from pet.settings_slot_config import route_settings_config

    def slot0():
        return route_settings_config(Config(base=tmp_path, instance_id="slot-0"))

    cfg = slot0()
    assert cfg.get("click_show_self_talk", False) is False
    cfg.set("click_sound_enabled", False)
    cfg.set("click_show_self_talk", True)
    assert cfg.save() is True

    reloaded = slot0()
    assert reloaded.get("click_sound_enabled", True) is False
    assert reloaded.get("click_show_self_talk", False) is True



def test_structured_manifest_keeps_mirrors_and_integrity_fields(monkeypatch):
    import io

    def fake_ok(*args, **kwargs):
        body = json.dumps({
            "version": "4.3.0",
            "assets": {
                "dsh-pet-standalone-setup.exe": {
                    "fileName": "dsh-pet-standalone-setup.exe",
                    "urls": [
                        "https://github.com/MerZlin/dsh-pet-indesktop/releases/download/v4.3.0/a.exe",
                        "https://cdn.jsdelivr.net/gh/MerZlin/dsh-pet-indesktop@v4.3.0/a.exe",
                    ],
                    "size": 123,
                    "sha256": "A" * 64,
                    "platform": "windows",
                    "kind": "installer",
                },
            },
        }).encode()
        return io.BytesIO(body)

    monkeypatch.setattr(updater, "trusted_urlopen", fake_ok)
    release = updater.latest_release()
    detail = release["asset_details"]["dsh-pet-standalone-setup.exe"]
    assert detail["urls"][1].startswith("https://cdn.jsdelivr.net")
    assert detail["size"] == 123
    assert detail["sha256"] == "a" * 64


def test_download_asset_verifies_size_and_sha256(tmp_path, monkeypatch):
    import hashlib

    payload = b"installer-payload"
    digest = hashlib.sha256(payload).hexdigest()

    class Response:
        headers = {"Content-Length": str(len(payload))}

        def __enter__(self):
            return self

        def __exit__(self, *_args):
            return False

        def read(self, size=-1):
            nonlocal payload
            chunk, payload = payload, b""
            return chunk

    monkeypatch.setattr(
        updater,
        "trusted_urlopen",
        lambda *args, **kwargs: Response(),
    )
    path = updater.download_asset(
        {
            "name": "dsh-pet-standalone-setup.exe",
            "urls": ["https://github.com/PangBai-x/dsh-pet-indesktop/releases/download/v4.3.0/a.exe"],
            "size": len(b"installer-payload"),
            "sha256": digest,
        },
        tmp_path,
    )
    assert path.read_bytes() == b"installer-payload"


def test_download_asset_rejects_untrusted_origin(tmp_path):
    import pytest

    with pytest.raises(RuntimeError, match="untrusted URL"):
        updater.download_asset(
            {"name": "a.exe", "urls": ["http://evil.example/a.exe"]},
            tmp_path,
        )


def test_select_windows_installer_supports_legacy_and_structured_assets(monkeypatch):
    monkeypatch.setattr(updater, "os", _ns_shim(os, name="nt"))
    release = {
        "assets": {"whale-pet-standalone-webm-setup.exe": "https://github.com/MerZlin/dsh-pet-indesktop/releases/download/v4.3.0/a.exe"},
        "asset_details": {},
    }
    asset = updater.select_windows_installer(release, include_chat=False)
    assert asset["name"] == "whale-pet-standalone-webm-setup.exe"
    assert asset["urls"]
