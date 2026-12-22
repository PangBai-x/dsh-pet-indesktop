# -*- coding: utf-8 -*-
"""截图翻译的官方 API 供应商（D87 / R20 追加）：百度通用文本翻译 / 百度大模型文本翻译 / 阿里云机器翻译通用版。

只做**纯文本**翻译：截图先由本地 OCR 取字（隐私红线：原图不出本机），再把
识别出的文字交给官方翻译 API。三家都支持源语言 ``auto``：

- 百度通用文本翻译：``POST https://fanyi-api.baidu.com/api/trans/vip/translate``，
  ``sign = md5(appid + q + salt + secret)``（q 在签名前不做 URL encode）；
  标准/高级/尊享同一接口，单次上限 1000/6000/6000 字符、QPS 1/10/100。
- 百度大模型文本翻译（R20 追加）：``POST https://fanyi-api.baidu.com/ait/api/aiTextTranslate``，
  JSON 请求体，同样的 appid+sign 鉴权（也支持 Bearer API Key），``model_type=llm``；
  单次上限 6000 字符（建议 ≤2000），与通用文本翻译是**两个独立服务**、各自计费
  ——通用额度不够时用这条，或两条一起挂在链上。
- 阿里云：``TranslateGeneral``（2018-10-12，RPC 签名，HMAC-SHA1），
  ``https://mt.cn-hangzhou.aliyuncs.com/``，单次 <5000 字符、QPS 50。

图片翻译会把原图送云（违背本地 OCR 的隐私口径），文档/领域翻译则是长文本/领域
场景，不属于本功能。供应商链与兜底规则见 D15 / D87；D93 起链上元素是**实例**
（``translation.providers[*]``，同一家可以有多个账号，各自按条目 id 取自己的
密钥），列表顺序仍是优先级。
"""

from __future__ import annotations

import base64
import hashlib
import hmac
import json
import logging
import secrets
import time
import urllib.error
import urllib.parse
import urllib.request
import uuid
from datetime import datetime, timezone

from . import translation_secrets

log = logging.getLogger("dsh-pet-standalone")

__all__ = [
    "TranslateApiError",
    "configured_provider_ids",
    "configured_providers",
    "translate_with_api",
    "split_text",
    "resolve_target_label",
    "baidu_sign",
    "aliyun_signature",
]

BAIDU_ENDPOINT = "https://fanyi-api.baidu.com/api/trans/vip/translate"
#: R20 追加：百度大模型文本翻译（与通用文本翻译是两个独立服务、独立额度）。
BAIDU_LLM_ENDPOINT = "https://fanyi-api.baidu.com/ait/api/aiTextTranslate"
ALIYUN_ENDPOINT = "https://mt.cn-hangzhou.aliyuncs.com/"

#: 留一点余量：百度标准版单次上限 1000 字符（高级/尊享 6000），阿里云 <5000。
BAIDU_CHUNK_CHARS = 900
#: 大模型接口上限 6000，官方建议单次 ≤2000；取 1800 兼顾长截图与响应时延。
BAIDU_LLM_CHUNK_CHARS = 1800
ALIYUN_CHUNK_CHARS = 4500
#: 百度标准版 QPS=1；分块时主动让一拍（单块常见路径零等待）。大模型接口
#: 同样按保守频率串行，避免 59004（QPS 超限）。
BAIDU_CHUNK_INTERVAL_S = 1.05
#: 翻译是短文本快调用；超过这个时间就明确报错，不无限等。
HTTP_TIMEOUT_S = 20.0

_TARGET_CODES = {
    "中文": {"baidu": "zh", "baidu_llm": "zh", "aliyun": "zh"},
    "English": {"baidu": "en", "baidu_llm": "en", "aliyun": "en"},
    "日本語": {"baidu": "jp", "baidu_llm": "jp", "aliyun": "ja"},
}

_BAIDU_ERRORS = {
    "52001": "百度翻译请求超时",
    "52003": "百度翻译未授权（检查 AppID 是否正确、服务是否已开通）",
    "54001": "百度翻译签名错误（检查 AppID / 密钥）",
    "54003": "百度翻译访问频率受限（标准版 QPS=1，可认证后切换高级版）",
    "54004": "百度翻译账户余额不足",
    "54005": "百度翻译长文本请求过于频繁",
    "58001": "百度翻译不支持该语言方向",
    "58002": "百度翻译服务当前已关闭",
    "58003": "百度翻译此 IP 已被封禁（同一 IP 当日使用多个 APPID）",
    "53001": "百度大模型翻译请求参数格式错误（salt 必须是数字，不是随机字符串）",
    "58004": "百度翻译模型参数错误（大模型接口只认 llm / nmt）",
    "59002": "百度翻译指令过长（翻译指令上限 500 字符）",
    "59003": "百度翻译请求文本过长（单次上限 6000 字符）",
    "59004": "百度翻译 QPS 超限（调用太频繁，稍后再试）",
    "59005": "百度翻译标签保持参数非法",
    "59006": "百度翻译标签解析失败（标签未闭合或为空）",
    "59007": "百度翻译免翻标签超过 20 个",
    "90107": "百度翻译认证未通过或未生效",
    "20003": "百度翻译请求内容存在安全风险",
}

_ALIYUN_ERRORS = {
    "10004": "阿里云翻译缺少参数",
    "10005": "阿里云翻译不支持该语言方向",
    "10007": "阿里云翻译内部错误",
    "10008": "阿里云翻译文本过长",
    "10013": "阿里云翻译服务未开通或账户欠费",
}


class TranslateApiError(RuntimeError):
    """官方翻译 API 失败（消息是可直接给用户看的人话，不含密钥）。"""


def _is_cjk_majority(text: str) -> bool:
    body = "".join(str(text).split())
    if not body:
        return False
    cjk = sum(1 for ch in body if "\u4e00" <= ch <= "\u9fff")
    return cjk * 2 >= len(body)


def resolve_target_label(source: str, target: str | None) -> str:
    """把结果面板的语言选择归一成 ``中文 / English / 日本語``。

    ``auto``（或空）沿用既有判定：中日韩占多数 → 英文，否则中文；显式选择
    只接受面板提供的三项（也宽容中文别名/语言代码，方便程序化调用）。
    """
    value = str(target or "").strip()
    if value in ("", "auto"):
        return "English" if _is_cjk_majority(source) else "中文"
    if value in _TARGET_CODES:
        return value
    lowered = value.lower()
    if lowered in ("zh", "zh-cn", "zh-hans", "chinese", "中文（简体）", "简体中文"):
        return "中文"
    if lowered in ("en", "en-us", "en-gb", "english", "英文"):
        return "English"
    if lowered in ("ja", "jp", "japanese", "日语", "日文"):
        return "日本語"
    raise TranslateApiError(f"不支持的目标语言：{value}")


def split_text(text: str, limit: int) -> list[str]:
    """按行把文本切成不超过 ``limit`` 字符的块（保留行边界）。

    单行超限时硬切——OCR 里偶有整段无换行的长文本，不能直接丢给 API。
    返回块之间用 ``\\n`` 拼接即可还原原文的段落结构。
    """
    source = str(text or "")
    if not source:
        return []
    if len(source) <= limit:
        return [source]
    chunks: list[str] = []
    buf: list[str] = []
    size = 0

    def flush() -> None:
        nonlocal buf, size
        if buf:
            chunks.append("\n".join(buf))
            buf = []
            size = 0

    for line in source.split("\n"):
        if len(line) > limit:
            flush()
            for start in range(0, len(line), limit):
                chunks.append(line[start:start + limit])
            continue
        extra = (1 if buf else 0) + len(line)
        if buf and size + extra > limit:
            flush()
        buf.append(line)
        size += (1 if len(buf) > 1 else 0) + len(line)
    flush()
    return chunks


def _target_code(provider: str, label: str) -> str:
    try:
        return _TARGET_CODES[label][provider]
    except KeyError as exc:  # pragma: no cover - resolve_target_label 已挡住
        raise TranslateApiError(f"不支持的目标语言：{label}") from exc


def _read_json(request: urllib.request.Request, provider: str) -> dict:
    try:
        with urllib.request.urlopen(request, timeout=HTTP_TIMEOUT_S) as response:
            raw = response.read().decode("utf-8", "replace")
    except urllib.error.HTTPError as exc:
        detail = ""
        try:
            detail = exc.read(2048).decode("utf-8", "replace")
        except Exception:
            pass
        raise TranslateApiError(
            f"{provider} HTTP {exc.code}：{_short(detail) or exc.reason}"
        ) from exc
    except TimeoutError as exc:
        raise TranslateApiError(f"{provider}请求超时：服务没在规定时间回答") from exc
    except (urllib.error.URLError, OSError) as exc:
        reason = getattr(exc, "reason", exc)
        raise TranslateApiError(f"{provider}网络连接失败：{reason}") from exc
    try:
        data = json.loads(raw)
    except ValueError as exc:
        raise TranslateApiError(f"{provider}返回了无法解析的响应") from exc
    if not isinstance(data, dict):
        raise TranslateApiError(f"{provider}返回了意外的响应形状")
    return data


def _short(value: str) -> str:
    return " ".join(str(value or "").split())[:300]


def baidu_sign(appid: str, text: str, salt: str, secret: str) -> str:
    """百度签名：``md5(appid + q + salt + secret)``，32 位小写。

    注意 q 在拼签名时**不能**先 URL encode（百度文档 FAQ 的高频踩坑）；
    URL encode 由发送请求时的表单编码统一完成。
    """
    raw = f"{appid}{text}{salt}{secret}"
    return hashlib.md5(raw.encode("utf-8")).hexdigest()


def _translate_baidu(text: str, entry: dict, target_label: str) -> str:
    """百度条目：``entry`` = ``{"id": 实例 id, "type": "baidu", "appid": ...}``。"""
    appid = str(entry.get("appid", "") or "").strip()
    secret = translation_secrets.get(translation_secrets.ref_for(entry.get("id", "")))
    if not appid or not secret:
        raise TranslateApiError("百度翻译未配置（缺 AppID 或密钥）")
    to_code = _target_code("baidu", target_label)
    translated: list[str] = []
    for index, chunk in enumerate(split_text(text, BAIDU_CHUNK_CHARS)):
        if index:
            time.sleep(BAIDU_CHUNK_INTERVAL_S)
        salt = uuid.uuid4().hex
        form = {
            "q": chunk,
            "from": "auto",
            "to": to_code,
            "appid": appid,
            "salt": salt,
            "sign": baidu_sign(appid, chunk, salt, secret),
        }
        request = urllib.request.Request(
            BAIDU_ENDPOINT,
            data=urllib.parse.urlencode(form).encode("utf-8"),
            method="POST",
            headers={
                "Content-Type": "application/x-www-form-urlencoded",
                "User-Agent": "Mozilla/5.0 (Windows NT 10.0; Win64; x64)",
            },
        )
        payload = _read_json(request, "百度翻译")
        error_code = payload.get("error_code")
        if error_code:
            message = _BAIDU_ERRORS.get(str(error_code), f"百度翻译错误 {error_code}")
            raise TranslateApiError(message)
        results = payload.get("trans_result")
        if not isinstance(results, list) or not results:
            raise TranslateApiError("百度翻译没有返回译文")
        translated.append("\n".join(
            str(item.get("dst", "")) for item in results if isinstance(item, dict)
        ))
    result = "\n".join(part for part in translated if part != "")
    if not result.strip():
        raise TranslateApiError("百度翻译没有返回译文")
    return result


def _baidu_error_message(payload: dict, provider: str) -> str:
    """错误码 → 人话；服务端还给了 error_msg 时一并带上（红线 7，不许只剩一个码）。"""
    code = str(payload.get("error_code") or "")
    message = _BAIDU_ERRORS.get(code, f"{provider}错误")
    detail = _short(str(payload.get("error_msg", "")))
    if detail:
        return f"{message}（{code}：{detail}）" if code else f"{message}（{detail}）"
    return f"{message}（{code}）" if code else message


def _baidu_llm_request(body: dict, secret: str, *, bearer: bool = False) -> dict:
    """发一次大模型请求；``bearer`` = 用 API Key 代替 sign 鉴权。"""
    headers = {
        "Content-Type": "application/json",
        "User-Agent": "Mozilla/5.0 (Windows NT 10.0; Win64; x64)",
    }
    if bearer:
        headers["Authorization"] = f"Bearer {secret}"
    request = urllib.request.Request(
        BAIDU_LLM_ENDPOINT,
        data=json.dumps(body, ensure_ascii=False).encode("utf-8"),
        method="POST",
        headers=headers,
    )
    return _read_json(request, "百度大模型翻译")


def _translate_baidu_llm(text: str, entry: dict, target_label: str) -> str:
    """百度大模型文本翻译条目（R20 追加）：JSON + ``model_type=llm``，sign / Bearer 双鉴权。

    实测纠偏：文档说 ``salt`` 是「字母或数字的字符串」，但服务端按 **uint64**
    解析——uuid 的 32 位十六进制串会直接报 ``53001 parse json body error``，
    连 18 位十进制字符串也不行；必须发 **JSON 数字**（签名仍用它的十进制串）。
    """
    appid = str(entry.get("appid", "") or "").strip()
    secret = translation_secrets.get(translation_secrets.ref_for(entry.get("id", "")))
    if not appid or not secret:
        raise TranslateApiError("百度大模型翻译未配置（缺 AppID 或密钥）")
    to_code = _target_code("baidu_llm", target_label)
    translated: list[str] = []
    for index, chunk in enumerate(split_text(text, BAIDU_LLM_CHUNK_CHARS)):
        if index:
            time.sleep(BAIDU_CHUNK_INTERVAL_S)
        # uint64 范围内的随机数：JSON 里发数字，sign 里用同一串十进制文本。
        salt = str(secrets.randbelow(10 ** 10))
        body = {
            "appid": appid,
            "q": chunk,
            "from": "auto",
            "to": to_code,
            "salt": int(salt),
            "sign": baidu_sign(appid, chunk, salt, secret),
            "model_type": "llm",
        }
        payload = _baidu_llm_request(body, secret)
        if str(payload.get("error_code")) == "54001":
            # 用户可能填的是控制台的 API Key（文档推荐）而不是「密钥」（sign 用）：
            # 同一份值换 Bearer 再试一次，省得用户猜该填哪个。
            payload = _baidu_llm_request(body, secret, bearer=True)
        error_code = payload.get("error_code")
        if error_code:
            raise TranslateApiError(_baidu_error_message(payload, "百度大模型翻译"))
        results = payload.get("trans_result")
        if not isinstance(results, list) or not results:
            raise TranslateApiError("百度大模型翻译没有返回译文")
        translated.append("\n".join(
            str(item.get("dst", "")) for item in results if isinstance(item, dict)
        ))
    result = "\n".join(part for part in translated if part != "")
    if not result.strip():
        raise TranslateApiError("百度大模型翻译没有返回译文")
    return result


def _percent_encode(value) -> str:
    """阿里云 RPC 签名要求的 RFC3986 编码（空格 %20、* 编码、~ 不编码）。"""
    return urllib.parse.quote(str(value), safe="~")


def aliyun_signature(params: dict[str, str], secret: str, *, method: str = "GET") -> str:
    """阿里云 RPC 签名：HMAC-SHA1(secret + "&", "<METHOD>&%2F&" + 编码后的规范化查询)。"""
    canonical = "&".join(
        f"{_percent_encode(key)}={_percent_encode(value)}"
        for key, value in sorted(params.items())
    )
    string_to_sign = f"{method}&%2F&" + _percent_encode(canonical)
    digest = hmac.new(
        (secret + "&").encode("utf-8"),
        string_to_sign.encode("utf-8"),
        hashlib.sha1,
    ).digest()
    return base64.b64encode(digest).decode("ascii")


def _translate_aliyun(text: str, entry: dict, target_label: str) -> str:
    """阿里云条目：``entry`` = ``{"id": 实例 id, "type": "aliyun", "access_key_id": ...}``。"""
    access_key_id = str(entry.get("access_key_id", "") or "").strip()
    secret = translation_secrets.get(translation_secrets.ref_for(entry.get("id", "")))
    if not access_key_id or not secret:
        raise TranslateApiError("阿里云翻译未配置（缺 AccessKeyId 或 Secret）")
    target_code = _target_code("aliyun", target_label)
    translated: list[str] = []
    for chunk in split_text(text, ALIYUN_CHUNK_CHARS):
        params = {
            "Action": "TranslateGeneral",
            "Version": "2018-10-12",
            "Format": "JSON",
            "AccessKeyId": access_key_id,
            "SignatureMethod": "HMAC-SHA1",
            "SignatureVersion": "1.0",
            "SignatureNonce": uuid.uuid4().hex,
            "Timestamp": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
            "FormatType": "text",
            "Scene": "general",
            "SourceLanguage": "auto",
            "TargetLanguage": target_code,
            "SourceText": chunk,
        }
        # 长文本走 POST：4500 字符百分号编码后远超常见 URL 长度上限；RPC 签名
        # 的 method 段随之改为 POST（与参数放在 body 的形态一致）。
        params["Signature"] = aliyun_signature(params, secret, method="POST")
        body = urllib.parse.urlencode(params).encode("utf-8")
        request = urllib.request.Request(
            ALIYUN_ENDPOINT,
            data=body,
            method="POST",
            headers={
                "Content-Type": "application/x-www-form-urlencoded",
                "User-Agent": "Mozilla/5.0 (Windows NT 10.0; Win64; x64)",
            },
        )
        payload = _read_json(request, "阿里云翻译")
        code = str(payload.get("Code", ""))
        if code != "200":
            message = _ALIYUN_ERRORS.get(code, f"阿里云翻译错误 {code or '未知'}")
            detail = _short(str(payload.get("Message", "")))
            raise TranslateApiError(message + (f"（{detail}）" if detail else ""))
        data = payload.get("Data")
        value = data.get("Translated") if isinstance(data, dict) else None
        if not isinstance(value, str) or not value.strip():
            raise TranslateApiError("阿里云翻译没有返回译文")
        translated.append(value)
    return "\n".join(translated)


_CRED_FIELDS = {"baidu": "appid", "baidu_llm": "appid", "aliyun": "access_key_id"}
_PROVIDER_TYPES = ("baidu", "baidu_llm", "aliyun")


def _entry_ready(entry: dict) -> bool:
    """该条目的编号与密钥是否都在（缺一项就不参与链）。"""
    field = _CRED_FIELDS.get(str(entry.get("type")))
    if not field:
        return False
    if not str(entry.get(field, "") or "").strip():
        return False
    return bool(translation_secrets.get(translation_secrets.ref_for(entry.get("id", ""))))


def _provider_entries(data: dict) -> list[dict]:
    """有序供应商条目（D93）：``translation.providers`` 列表顺序即优先级。

    同一家可以出现多次（多个账号），各自有稳定 id（密钥按 id 存）。
    未经 ``Config`` 归一的旧形状就地兜底：D92 的字符串列表（编号取顶层键）与
    D15 的 ``provider`` + ``fallback``。
    """
    raw = data.get("providers")
    if not isinstance(raw, list):
        primary = "aliyun" if str(data.get("provider", "baidu")).strip().lower() == "aliyun" else "baidu"
        other = "baidu" if primary == "aliyun" else "aliyun"
        raw = [primary, other] if bool(data.get("fallback", True)) else [primary]
    entries: list[dict] = []
    taken: set[str] = set()
    for item in raw:
        if isinstance(item, dict):
            kind = str(item.get("type") or "").strip().lower()
            if kind not in _PROVIDER_TYPES:
                continue
            field = _CRED_FIELDS[kind]
            entry_id = str(item.get("id") or "").strip().lower() or kind
            entry = {"id": entry_id, "type": kind, field: str(item.get(field, "") or "").strip()}
        else:
            kind = str(item or "").strip().lower()
            if kind not in _PROVIDER_TYPES:
                continue
            field = _CRED_FIELDS[kind]
            legacy_key = {"baidu": "baidu_appid", "aliyun": "aliyun_access_key_id"}.get(kind, "")
            entry = {
                "id": kind,
                "type": kind,
                field: str(data.get(legacy_key, "") or "").strip(),
            }
        # id 撞车（手改配置）：后到的那条让位，避免两条共用同一份钥匙串密钥。
        base = entry["id"]
        index = 2
        while entry["id"] in taken:
            entry["id"] = f"{base}-{index}"
            index += 1
        taken.add(entry["id"])
        entries.append(entry)
    return entries


def configured_providers(config) -> list[dict]:
    """按**列表顺序**返回已配置齐全的供应商条目（空 = 一家都没添加）。

    列表里没配齐（缺编号/密钥）的条目跳过——用户加了但还没填完的那一家不参与；
    全都未配齐时调用方显式报「要先添加翻译服务」（D124 起没有聊天模型兜底）。
    已配齐的按顺序依次尝试（顺序本身就是降级链）。
    """
    data = config.get("translation") if hasattr(config, "get") else config
    if not isinstance(data, dict):
        return []
    return [entry for entry in _provider_entries(data) if _entry_ready(entry)]


def configured_provider_ids(config) -> list[str]:
    """链上已配齐的供应商**类型**序列（诊断/兼容用；同一家多账号会重复出现）。"""
    return [str(entry["type"]) for entry in configured_providers(config)]


def translate_with_api(text: str, config, *, target: str | None = None) -> str | None:
    """用官方 API 翻译；返回 ``None`` = 一家都没添加（调用方显式报错，不换路）。

    按 ``translation.providers`` 的顺序依次尝试（顺序即优先级；同一家的多个账号
    各自是一条，前一个失败才轮到后一个）。已配置但全部失败 → 抛
    :class:`TranslateApiError`，**不**回退聊天模型（D15：用户选了翻译这条路，
    失败就是这条路的失败，显式报错）。
    """
    entries = configured_providers(config)
    if not entries:
        return None
    source = str(text or "").strip()
    if not source:
        raise TranslateApiError("没有可翻译的文字")
    label = resolve_target_label(source, target)
    failures: list[str] = []
    for entry in entries:
        kind = entry["type"]
        display = {"baidu": "百度", "baidu_llm": "百度大模型", "aliyun": "阿里云"}.get(kind, kind)
        try:
            if kind == "baidu":
                return _translate_baidu(source, entry, label)
            if kind == "baidu_llm":
                return _translate_baidu_llm(source, entry, label)
            return _translate_aliyun(source, entry, label)
        except TranslateApiError as exc:
            log.warning("翻译供应商失败（%s / %s）：%s", entry.get("id"), kind, exc)
            failures.append(f"{display}：{exc}")
    raise TranslateApiError("；".join(failures) or "翻译失败")