# -*- coding: utf-8 -*-
"""联网检查、下载并启动 dsh-pet 更新安装包。

更新协议刻意保持为静态 JSON + 完整 Inno Setup 安装包：manifest 可以通过
GitHub API / CDN 多源获取，安装包则按 manifest 中的 URL 顺序回退。客户端在
启动安装器前校验 HTTPS、大小和 SHA-256，避免把网络错误当成可执行文件运行。
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import subprocess
import tempfile
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path
from typing import Callable

from . import __version__

APP_VERSION = __version__
#: 检查更新查 fork 自己的发布页（R23 / 2026-12-14，用户口径「检查更新换成咱们自己的仓库」）。
#: 判的是**已发布的最新 Release** 的版本号，和代码提交无关。查上游的不行：上游一发版，
#: fork 就会被提示「有新版本」，装上去等于把 fork 换回上游。
UPDATE_REPO = 'PangBai-x/dsh-pet-indesktop'
UPDATE_REPO_URL = f'https://github.com/{UPDATE_REPO}'
RELEASE_API = f'https://api.github.com/repos/{UPDATE_REPO}/releases/latest'
_UPDATE_JSON_URLS = (
    f'https://cdn.jsdelivr.net/gh/{UPDATE_REPO}@main/update.json',
    f'https://fastly.jsdelivr.net/gh/{UPDATE_REPO}@main/update.json',
    f'https://gcore.jsdelivr.net/gh/{UPDATE_REPO}@main/update.json',
)
#: 2026-12-21 起运行时不再持有上游仓库地址：角色包清单 / 素材都改由本仓库发布，
#: 右键「GitHub 项目页」也开本仓库。原作者署名保留在设置页（MIT 要求，纯文字链接）。
#: github.com 上只放行本仓库的路径（更新安装包 + 角色包素材）。
_TRUSTED_GITHUB_REPOS = (UPDATE_REPO,)
_USER_AGENT = 'dsh-pet-standalone-updater'
_TRUSTED_ASSET_HOSTS = {
    'github.com',
    'objects.githubusercontent.com',
    'github-releases.githubusercontent.com',
    'release-assets.githubusercontent.com',
    'cdn.jsdelivr.net',
    'fastly.jsdelivr.net',
    'gcore.jsdelivr.net',
    # GitHub 加速镜像（分件下载的回退线路；内容身份由 sha256 校验兜底，
    # 镜像本身不需要可信——投毒只会摘要不过、换下一条）
    'gh-proxy.com',
    'mirror.ghproxy.com',
}
_MAX_MANIFEST_BYTES = 2 * 1024 * 1024
_MAX_DOWNLOAD_BYTES = 1024 * 1024 * 1024

#: 更新源明确说「没有」时的提示。仓库私有时 GitHub 对匿名请求一律回 404（不暴露仓库是否存在），
#: 没发布过 Release 时 releases/latest 也是 404——两种现场分不开，所以一句话都说上。
UPDATE_SOURCE_UNAVAILABLE_MESSAGE = '拿不到发布信息：更新仓库是私有的，或还没有发布过版本。'
#: ``_fetch_json`` 的「源明确回 404」标记（与「没连上」的 None 区分开）。
_NOT_FOUND = object()


class UpdateSourceUnavailable(RuntimeError):
    """更新源明确说「没有」：仓库是私有的，或还没有发布过版本。

    不是网络问题——照实告诉用户，别让他去查网络（红线 7）。
    """


class _TrustedRedirect(urllib.request.HTTPRedirectHandler):
    """逐跳校验重定向：初始 URL 过白名单不够——重定向目标也必须 https +
    白名单主机，不许被跳板带到别的源（素材镜像 host 进白名单后，这条
    就是防"镜像当跳板"的闸）。
    """

    def redirect_request(self, req, fp, code, msg, headers, newurl):
        if not _trusted_https_url(newurl):
            raise urllib.error.HTTPError(
                req.full_url, code, f"重定向目标不在可信白名单: {newurl}", headers, fp)
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def trusted_urlopen(req_or_url, *, timeout: float):
    """带**逐跳重定向校验**的 urlopen（更新器与素材包下载的统一出口）。"""
    return urllib.request.build_opener(_TrustedRedirect()).open(req_or_url, timeout=timeout)


def _fetch_json(url: str, timeout: float):
    """GET JSON；拿不到返回 None。更新源明确回 404 时返回 ``_NOT_FOUND``。"""
    try:
        req = urllib.request.Request(
            url,
            headers={'Accept': 'application/json', 'User-Agent': _USER_AGENT},
        )
        with trusted_urlopen(req, timeout=timeout) as resp:
            raw = resp.read(_MAX_MANIFEST_BYTES + 1)
            if len(raw) > _MAX_MANIFEST_BYTES:
                return None
            return json.loads(raw.decode('utf-8'))
    except urllib.error.HTTPError as exc:
        # HTTPError 是 URLError 的子类，必须先于它接住：只有 404 算「源说没有」
        return _NOT_FOUND if exc.code == 404 else None
    except (urllib.error.URLError, OSError, ValueError):
        return None


def _trusted_https_url(url: str) -> bool:
    try:
        parsed = urllib.parse.urlparse(str(url))
    except ValueError:
        return False
    if parsed.scheme.lower() != 'https' or not parsed.hostname:
        return False
    host = parsed.hostname.lower().rstrip('.')
    if host in _TRUSTED_ASSET_HOSTS:
        if host.endswith('github.com') and host == 'github.com':
            return any(f'/{repo}/' in parsed.path for repo in _TRUSTED_GITHUB_REPOS)
        return True
    return False


def _asset_details(name: str, value) -> dict | None:
    """把旧版 name -> url 和新版结构化 asset 统一成内部结构。"""
    if isinstance(value, str):
        urls = [value]
        details = {}
    elif isinstance(value, dict):
        details = value
        urls = details.get('urls') or details.get('mirrors') or details.get('url')
        if isinstance(urls, str):
            urls = [urls]
        if not isinstance(urls, list):
            urls = []
    else:
        return None
    # 解析阶段保留旧版/测试/企业镜像地址；真正下载前再做 HTTPS +
    # trusted-origin 校验，这样检查更新仍能展示候选版本，同时不会执行不可信文件。
    urls = [str(url).strip() for url in urls if str(url).strip()]
    if not urls:
        return None
    result = {
        'name': str(details.get('fileName') or details.get('name') or name),
        'urls': urls,
        'url': urls[0],
        'size': int(details['size']) if str(details.get('size', '')).isdigit() else None,
        'sha256': str(details.get('sha256') or details.get('digest') or '').removeprefix('sha256:').strip().lower() or None,
        'platform': str(details.get('platform') or '').lower() or None,
        'kind': str(details.get('kind') or '').lower() or None,
        'variant': str(details.get('variant') or '').lower() or None,
    }
    return result


def _normalise_assets(raw_assets) -> tuple[dict[str, str], dict[str, dict]]:
    assets: dict[str, str] = {}
    details: dict[str, dict] = {}
    if not isinstance(raw_assets, dict):
        return assets, details
    for name, value in raw_assets.items():
        item = _asset_details(str(name), value)
        if item is None:
            continue
        key = str(name)
        assets[key] = item['url']
        details[key] = item
    return assets, details


def _release_from_payload(data: dict) -> dict | None:
    if not isinstance(data, dict) or not data.get('version'):
        return None
    assets, asset_details = _normalise_assets(data.get('assets') or {})
    return {
        'version': str(data['version']).lstrip('vV'),
        'html_url': str(data.get('html_url') or UPDATE_REPO_URL),
        'notes': str(data.get('notes') or ''),
        'assets': assets,
        'asset_details': asset_details,
    }


def latest_release(timeout: float = 5.0) -> dict | None:
    """多源查询最新版本信息（GitHub API 优先，静态 CDN 兜底）。

    三个 CDN 地址**全部**明确回 404 时抛 :class:`UpdateSourceUnavailable`：它们对匿名请求
    的 404 不受 GitHub API 限流影响，是「更新信息不可公开读取」的确凿证据。其余拿不到的
    情况（连不上、被限流、清单残缺）照旧返回 None，由调用方按网络问题处理。
    """
    release = _fetch_json(RELEASE_API, timeout)
    if isinstance(release, dict) and release.get('tag_name'):
        assets, asset_details = _normalise_assets({
            str(a['name']): {
                'url': str(a['browser_download_url']),
                'size': a.get('size'),
                'digest': a.get('digest'),
                'name': str(a['name']),
            }
            for a in release.get('assets', [])
            if a.get('name') and a.get('browser_download_url')
        })
        return {
            'version': str(release['tag_name']).lstrip('vV'),
            'html_url': str(release.get('html_url') or UPDATE_REPO_URL),
            'notes': str(release.get('body') or ''),
            'assets': assets,
            'asset_details': asset_details,
        }
    not_found = 0
    for url in _UPDATE_JSON_URLS:
        data = _fetch_json(url, timeout)
        if data is _NOT_FOUND:
            not_found += 1
            continue
        result = _release_from_payload(data) if isinstance(data, dict) else None
        if result is not None:
            return result
    if not_found == len(_UPDATE_JSON_URLS):
        raise UpdateSourceUnavailable(UPDATE_SOURCE_UNAVAILABLE_MESSAGE)
    return None


def release_page_url(release: dict | None) -> str:
    """「打开下载页」的目的地：只认本仓库，CDN 清单里的旧 html_url 一律不认。

    历史 ``update.json`` 是 fork 时从上游抄来的 v4.4.0 静态清单，``html_url``
    与 8 个资产地址都指 ``MerZlin/dsh-pet-indesktop``。GitHub API 一旦限流 /
    不通，``latest_release`` 会走 CDN 兜底把那个旧地址带回来，设置页点
    「打开下载页」就跳到上游仓库——等于把 fork 换回上游。这里在最后一跳
    再做一次归属校验：只有 https + github.com + 本仓库路径才放行，其余
    （含空值）一律回本仓库 Releases 页。
    """
    url = str((release or {}).get("html_url") or "")
    try:
        parsed = urllib.parse.urlparse(url)
    except ValueError:
        return UPDATE_REPO_URL
    if parsed.scheme.lower() == "https" and parsed.hostname:
        host = parsed.hostname.lower().rstrip(".")
        path = parsed.path.lower()
        prefix = f"/{UPDATE_REPO.lower()}"
        if host == "github.com" and (path == prefix or path.startswith(prefix + "/")):
            return url
    return UPDATE_REPO_URL


def version_parts(tag: str) -> list[int]:
    out: list[int] = []
    for seg in str(tag).lstrip('vV').split('.'):
        digits = ''
        for ch in seg:
            if ch.isdigit():
                digits += ch
            else:
                break
        out.append(int(digits) if digits else 0)
    return out


def is_newer(latest_tag: str, current: str = APP_VERSION) -> bool:
    return version_parts(latest_tag) > version_parts(current)


def select_windows_installer(release: dict, *, include_chat: bool = True) -> dict | None:
    """按当前 Windows 构建变体选择 Inno Setup 安装包。"""
    if os.name != 'nt' or not isinstance(release, dict):
        return None
    # 4.4.68 起产物名改为 dsh-pet-standalone；旧名仍认一版，已发布的旧版
    # 客户端/只带旧资产名的 Release 不会因此找不到安装包。
    wanted_names = (('dsh-pet-standalone-setup.exe',
                     'whale-pet-standalone-webm-chat-setup.exe')
                    if include_chat else
                    ('dsh-pet-standalone-webm-setup.exe',
                     'whale-pet-standalone-webm-setup.exe'))
    details_map = release.get('asset_details') or {}
    urls_map = release.get('assets') or {}
    for wanted in wanted_names:
        details = details_map.get(wanted)
        if details is not None:
            return details
        url = urls_map.get(wanted)
        if url:
            return _asset_details(wanted, url)
    return None


def _safe_filename(name: str) -> str:
    value = Path(str(name)).name
    value = re.sub(r'[^A-Za-z0-9._() -]+', '_', value).strip(' .')
    return value or 'dsh-pet-update.exe'


def download_asset(
    asset: dict,
    target_dir: str | os.PathLike,
    *,
    timeout: float = 30.0,
    progress: Callable[[int, int | None], None] | None = None,
) -> Path:
    """下载并验证安装包；某个镜像失败会尝试下一个镜像。"""
    urls = list(asset.get('urls') or ([asset.get('url')] if asset.get('url') else []))
    expected_size = asset.get('size')
    expected_hash = str(asset.get('sha256') or '').lower() or None
    if not any(_trusted_https_url(url) for url in urls):
        raise RuntimeError('untrusted URL: ' + (urls[0] if urls else ''))
    if expected_size is None or expected_hash is None:
        raise ValueError('更新资产缺少 size 或 SHA-256，已停止自动安装')
    target_dir = Path(target_dir)
    target_dir.mkdir(parents=True, exist_ok=True)
    final_path = target_dir / _safe_filename(asset.get('name') or 'dsh-pet-update.exe')
    errors = []
    for url in urls:
        if not _trusted_https_url(url):
            errors.append(f'untrusted URL: {url}')
            continue
        partial = final_path.with_suffix(final_path.suffix + '.part')
        digest = hashlib.sha256()
        total = int(expected_size) if expected_size is not None else None
        received = 0
        try:
            req = urllib.request.Request(url, headers={'User-Agent': _USER_AGENT})
            with trusted_urlopen(req, timeout=timeout) as response, partial.open('wb') as output:
                header_total = response.headers.get('Content-Length')
                if total is None and header_total and header_total.isdigit():
                    total = int(header_total)
                while True:
                    chunk = response.read(1024 * 1024)
                    if not chunk:
                        break
                    received += len(chunk)
                    if received > _MAX_DOWNLOAD_BYTES or (total is not None and received > total):
                        raise ValueError('download exceeds declared size')
                    digest.update(chunk)
                    output.write(chunk)
                    if progress:
                        progress(received, total)
            if total is not None and received != total:
                raise ValueError(f'size mismatch: expected {total}, got {received}')
            actual_hash = digest.hexdigest()
            if expected_hash and actual_hash != expected_hash:
                raise ValueError(f'SHA-256 mismatch: expected {expected_hash}, got {actual_hash}')
            partial.replace(final_path)
            return final_path
        except (urllib.error.URLError, OSError, ValueError) as exc:
            errors.append(f'{url}: {exc}')
            try:
                partial.unlink(missing_ok=True)
            except OSError:
                pass
    raise RuntimeError('；'.join(errors) or '没有可用的下载地址')


def can_auto_install() -> bool:
    """仅冻结的 Windows 安装版允许自动拉起安装器。"""
    return os.name == 'nt' and bool(getattr(__import__('sys'), 'frozen', False))


def start_installer(installer_path: str | os.PathLike) -> None:
    """启动 Inno Setup 安装器；调用方随后退出当前应用。"""
    path = str(Path(installer_path).resolve())
    if os.name != 'nt':
        raise RuntimeError('当前平台不支持自动安装，请打开下载页手动更新。')
    if not Path(path).is_file():
        raise FileNotFoundError(path)
    flags = getattr(subprocess, 'DETACHED_PROCESS', 0) | getattr(subprocess, 'CREATE_NEW_PROCESS_GROUP', 0)
    subprocess.Popen(
        [path, '/SILENT', '/CLOSEAPPLICATIONS', '/NORESTART'],
        close_fds=True,
        creationflags=flags,
        cwd=str(Path(path).parent),
    )


def update_cache_dir(config_dir: str | os.PathLike | None = None) -> Path:
    if config_dir:
        return Path(config_dir) / 'updates'
    return Path(tempfile.gettempdir()) / 'dsh-pet-updates'
