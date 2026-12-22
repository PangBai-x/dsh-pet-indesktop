# -*- coding: utf-8 -*-
"""自动更新功能的 UI/进程接线回归。"""

from __future__ import annotations

import pytest

pytest.importorskip("PySide6")


def _qapp():
    from PySide6.QtWidgets import QApplication

    return QApplication.instance() or QApplication([])


def test_settings_has_version_footer_and_update_page(tmp_path, monkeypatch):
    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    _qapp()
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    dialog = settings_mod.ModernSettingsDialog(Config(tmp_path), include_ai=False)
    try:
        labels = [dialog.sidebar.item(i).text() for i in range(dialog.sidebar.count())]
        assert labels[-1] == "更新"
        assert dialog.version_footer.objectName() == "settingsVersion"
        assert dialog.version_footer.text().startswith("版本 v")
        assert dialog.update_page.findChild(settings_mod.QPushButton, "checkUpdateButton") is not None
        assert dialog.update_page.findChild(settings_mod.QPushButton, "installUpdateButton") is not None
        assert dialog.select_page("更新") is True
        assert dialog.sidebar.currentItem().text() == "更新"
    finally:
        dialog.close()


def test_settings_update_page_does_not_write_config(tmp_path, monkeypatch):
    from pet import updater
    from pet.config import Config
    from pet.update_settings import UpdatePage

    _qapp()
    config = Config(tmp_path)
    before = config.path.read_bytes() if config.path.exists() else None
    page = UpdatePage(config, include_chat=False)
    # 模拟版本必须比当前 __version__ 新（版本号会随发布上涨，写死必腐坏）。
    # 用产品的 version_parts 取当前版本再把末段 +1：比较规则与更新检查同源，
    # 版本写法以后再变（2026-12-14 前带 -whale.N 后缀）也不用改这里。
    from pet import __version__ as _cur
    from pet.updater import version_parts
    _parts = version_parts(_cur)
    _parts[-1] += 1
    newer = ".".join(str(x) for x in _parts)
    release = {
        "version": newer,
        "notes": "notes",
        "assets": {},
        "asset_details": {},
        "html_url": "https://github.com/MerZlin/dsh-pet-indesktop/releases",
    }
    page._on_check_finished(release)
    assert page.status_label.text().startswith(f"发现 v{newer}")
    after = config.path.read_bytes() if config.path.exists() else None
    assert after == before
    page.close()


def test_settings_process_page_deep_link_is_passed(tmp_path, monkeypatch):
    from pet.app import AppShell
    from pet.config import Config

    shell = AppShell.__new__(AppShell)
    shell.config = Config(tmp_path)
    shell._settings_process_running = lambda: False
    shell._settings_launch_pending = lambda: False
    shell._install_config_watcher = lambda: None
    shell._mark_settings_child = lambda active: None
    calls = []
    monkeypatch.setattr(
        shell,
        "_launch_settings_process",
        lambda instance=None, *, page=None: calls.append((instance, page)) or True,
    )
    instance = object()
    assert shell.open_settings_process(instance, page="更新") is True
    assert calls == [(instance, "更新")]


def test_settings_update_page_explains_unavailable_source(tmp_path, monkeypatch):
    """更新源明确说「没有」（私有仓库 / 没发布）：状态栏照实说原因、不赖网络；
    「打开下载页」打开的是 fork 自己的仓库。"""
    from pet import updater
    from pet.config import Config
    from pet.update_settings import UpdatePage

    _qapp()
    opened = []
    monkeypatch.setattr(
        "pet.update_settings.QDesktopServices.openUrl", lambda url: opened.append(url.toString())
    )
    page = UpdatePage(Config(tmp_path), include_chat=False)
    try:
        page._on_check_finished(
            updater.UpdateSourceUnavailable("拿不到发布信息：更新仓库是私有的，或还没有发布过版本。")
        )
        assert "私有" in page.status_label.text()
        assert "检查网络" not in page.status_label.text()
        assert page.manual_button.isEnabled()
        page.open_download_page()
        assert opened == [updater.UPDATE_REPO_URL]
    finally:
        page.close()


def test_update_page_download_link_never_points_upstream(tmp_path, monkeypatch):
    """CDN 兜底清单带回上游 html_url 时，打开下载页也只能落本仓库（4.4.77）。"""
    from pet.config import Config
    from pet.update_settings import UpdatePage

    _qapp()
    opened = []
    monkeypatch.setattr(
        "pet.update_settings.QDesktopServices.openUrl", lambda url: opened.append(url.toString())
    )
    page = UpdatePage(Config(tmp_path), include_chat=False)
    try:
        page.release = {
            "version": "4.4.77",
            "html_url": "https://github.com/MerZlin/dsh-pet-indesktop/releases/tag/v4.4.0",
        }
        page.open_download_page()
        assert opened == ["https://github.com/PangBai-x/dsh-pet-indesktop"]

        # 本仓库的具体 tag 页要原样放行（用户看到的是自己仓库的发布说明）。
        opened.clear()
        page.release["html_url"] = "https://github.com/PangBai-x/dsh-pet-indesktop/releases/tag/v4.4.72"
        page.open_download_page()
        assert opened == [page.release["html_url"]]
    finally:
        page.close()


def test_github_project_menu_action_opens_our_repo(monkeypatch):
    """右键「GitHub 项目页」不再把用户带到上游仓库（4.4.77）。"""
    from PySide6.QtWidgets import QMenu

    from pet import updater
    from pet.context_menus import registry

    _qapp()
    opened = []
    monkeypatch.setattr(
        "pet.context_menus.registry.QDesktopServices.openUrl",
        lambda url: opened.append(url.toString()),
    )
    menu = QMenu()
    try:
        registry._build_github(menu, object()).trigger()
        assert opened == [updater.UPDATE_REPO_URL]
    finally:
        menu.close()


def test_update_page_quits_app_after_launching_installer(tmp_path, monkeypatch):
    """安装器拉起后必须退出桌宠进程，否则旧 exe 占着文件，MoveFile 报错误代码 5。"""
    from pet import updater
    from pet.config import Config
    from pet.update_settings import UpdatePage

    _qapp()
    page = UpdatePage(Config(tmp_path), include_chat=False)
    started: list[str] = []
    quits: list[bool] = []
    monkeypatch.setattr(updater, "start_installer", lambda path: started.append(str(path)))
    monkeypatch.setattr(UpdatePage, "_quit_application", staticmethod(lambda: quits.append(True)))
    try:
        page._on_download_finished(tmp_path / "setup.exe")
    finally:
        page.close()
    assert started == [str(tmp_path / "setup.exe")]
    assert quits == [True], "启动安装器后必须退出应用"


def test_update_page_start_installer_failure_does_not_quit(tmp_path, monkeypatch):
    from pet import updater
    from pet.config import Config
    from pet.update_settings import UpdatePage

    _qapp()
    page = UpdatePage(Config(tmp_path), include_chat=False)
    quits: list[bool] = []
    monkeypatch.setattr(updater, "start_installer", lambda path: (_ for _ in ()).throw(RuntimeError("boom")))
    monkeypatch.setattr(UpdatePage, "_quit_application", staticmethod(lambda: quits.append(True)))
    try:
        page._on_download_finished(tmp_path / "setup.exe")
    finally:
        page.close()
    assert quits == []
    assert "无法启动安装器" in page.status_label.text()
