from __future__ import annotations

import importlib
import logging
import uuid
from dataclasses import asdict, dataclass, field
from datetime import datetime, timezone

def utc_now(): return datetime.now(timezone.utc).isoformat()

def _safe_float(v, default, lo=None, hi=None):
    """容错数值解析：配置被手改/损坏时回退默认值而不是抛异常。"""
    try:
        x = float(v)
    except (TypeError, ValueError):
        return default
    if lo is not None: x = max(lo, x)
    if hi is not None: x = min(hi, x)
    return x

def _safe_int(v, default, lo=None, hi=None):
    try:
        x = int(float(v))
    except (TypeError, ValueError):
        return default
    if lo is not None: x = max(lo, x)
    if hi is not None: x = min(hi, x)
    return x

THINKING_MODES=('auto','enabled','disabled')
REASONING_EFFORTS=('low','high','max')

def _choice(v, choices, default):
    v=str(v or '').strip().lower()
    return v if v in choices else default

# D78（2026-12-01 用户裁定）：项目默认端口 3080→3001——上游 `dsh web` 原生默认
# 3080 常被 DSH 桌面端/其他服务抢占（实测抢到后桌宠连接吃 405）。
DEFAULT_DSH_BASE_URL='http://127.0.0.1:3001'
#: 旧项目默认（whale.21 及以前）——存量配置恰好写它时一次性迁移到新默认（D78）；
#: 显式改过的地址原样保留。只认这一个精确值，不做端口级全量改写。
LEGACY_DSH_BASE_URL='http://127.0.0.1:3080'
#: DSH 连接口令的系统钥匙串条目（whale.8：口令不再明文落盘）
DSH_TOKEN_REF='dsh/token'
DEFAULT_DSH_ENTRY='pet-ai'

@dataclass
class DshSettings:
    """DSH 连接参数（M2.3，桌宠设置"连接"区；红线 8：只有连接面，无 LLM 配置）。

    enabled=False = 维持上游本地 provider（fork 过渡态）；DSH 原生形态终态下恒为 True。
    entry = /pet/v1 的 channel（D24：AI 对话=pet-ai / 文件识别=pet-files / 截图=pet-shot / 屏幕=pet-screen）。
    """
    enabled: bool=False; base_url: str=DEFAULT_DSH_BASE_URL; token: str=''; entry: str=DEFAULT_DSH_ENTRY
    @classmethod
    def from_dict(cls,raw):
        raw=raw if isinstance(raw,dict) else {}
        base_url=str(raw.get('base_url') or DEFAULT_DSH_BASE_URL).strip().rstrip('/')
        if base_url==LEGACY_DSH_BASE_URL: base_url=DEFAULT_DSH_BASE_URL  # D78：旧默认端口迁移
        entry=str(raw.get('entry') or DEFAULT_DSH_ENTRY).strip().lower()
        # 口令优先读系统钥匙串；旧配置里的明文 token 只作为一次性迁移来源
        token=SecretStore().get(DSH_TOKEN_REF) or str(raw.get('token') or '')
        return cls(bool(raw.get('enabled',False)),base_url or DEFAULT_DSH_BASE_URL,token,entry or DEFAULT_DSH_ENTRY)
    def to_dict(self,include_secrets=True):
        # token 是本机连接口令：include_secrets=False（写盘脱敏路径）时不落盘
        return {'enabled':self.enabled,'base_url':self.base_url,**({'token':self.token} if include_secrets else {}),'entry':self.entry}

@dataclass
class ProviderConfig:
    provider_id: str
    name: str='DeepSeek'; base_url: str='https://api.deepseek.com'; chat_path: str='/v1/chat/completions'; model: str='deepseek-v4-flash'; api_key_ref: str=''; api_key: str=''; timeout: float=60.0; temperature: float=0.7; max_tokens: int=2048; vision_model: str=''; vision_same_as_chat: bool=True; vision_base_url: str=''; vision_api_key_ref: str=''; vision_api_key: str=''; verify_ssl: bool=True
    # 深度思考：auto=不发送思考参数（沿用服务端默认；DeepSeek V4 默认开启思考）；enabled/disabled=显式开关
    thinking: str='auto'; reasoning_effort: str='high'
    @classmethod
    def from_dict(cls,pid,raw):
        c = cls(str(pid), str(raw.get('name', pid)), str(raw.get('base_url', 'https://api.deepseek.com')), str(raw.get('chat_path', '/v1/chat/completions')), str(raw.get('model', 'deepseek-v4-flash')), str(raw.get('api_key_ref', f'provider/{pid}')), str(raw.get('api_key', '')), _safe_float(raw.get('timeout', 60), 60.0, lo=1.), _safe_float(raw.get('temperature', .7), 0.7, lo=0., hi=2.), _safe_int(raw.get('max_tokens', 2048), 2048, lo=1), verify_ssl=bool(raw.get('verify_ssl', True)))
        c.vision_model=str(raw.get('vision_model','')); c.vision_same_as_chat=bool(raw.get('vision_same_as_chat',True))
        c.vision_base_url=str(raw.get('vision_base_url','')); c.vision_api_key_ref=str(raw.get('vision_api_key_ref','')); c.vision_api_key=str(raw.get('vision_api_key',''))
        c.thinking=_choice(raw.get('thinking','auto'),THINKING_MODES,'auto'); c.reasoning_effort=_choice(raw.get('reasoning_effort','high'),REASONING_EFFORTS,'high')
        return c
    def to_dict(self,include_secret=True):
        d=asdict(self); d.pop('provider_id',None)
        if not include_secret: d.pop('api_key',None); d.pop('vision_api_key',None)
        return d

@dataclass
class ChatSettings:
    # whale.8：本地 LLM 配置面（模型/提示词/联网搜索/记忆）整体摘除，只保留
    # provider 骨架供视觉（本地例外）与 DSH 连接使用；人格与模型都在 DSH 侧。
    enabled: bool=True; active_provider: str='openai-main'; history_message_limit: int=40; history_char_limit: int=24000; providers: dict[str,ProviderConfig]=field(default_factory=dict)
    # M2.3：DSH 原生后端连接面（enabled=True 时 ChatService 用 DshProvider，无本地回退）
    dsh: DshSettings=field(default_factory=DshSettings)
    @classmethod
    def defaults(cls):
        p=ProviderConfig('openai-main'); return cls(providers={p.provider_id:p})
    @classmethod
    def from_dict(cls,raw):
        raw=raw if isinstance(raw,dict) else {}; d=cls.defaults(); pr=raw.get('providers') if isinstance(raw.get('providers'),dict) else {}
        providers={str(k):ProviderConfig.from_dict(k,v) for k,v in pr.items() if isinstance(v,dict)} or d.providers
        active=str(raw.get('active_provider',next(iter(providers)))); active=active if active in providers else next(iter(providers))
        return cls(bool(raw.get('enabled',True)),active,_safe_int(raw.get('history_message_limit',40),40,lo=1),_safe_int(raw.get('history_char_limit',24000),24000,lo=100),providers,DshSettings.from_dict(raw.get('dsh')))
    def to_dict(self,include_secrets=True):
        return {'enabled':self.enabled,'active_provider':self.active_provider,'history_message_limit':self.history_message_limit,'history_char_limit':self.history_char_limit,'providers':{k:v.to_dict(include_secrets) for k,v in self.providers.items()},'dsh':self.dsh.to_dict(include_secrets)}
    @property
    def active_config(self):
        return self.providers[self.active_provider]

@dataclass
class ChatMessage:
    role: str; content: str; created_at: str=field(default_factory=utc_now); message_id: str=field(default_factory=lambda:uuid.uuid4().hex)
    # 仅供界面回显的思考过程 / 工具活动进度；不进模型上下文（PromptBuilder 只取 content）
    reasoning: str=''; activity: list[str]=field(default_factory=list)
    def to_dict(self):
        d=asdict(self)
        # 空值不落盘：旧会话文件格式不变，旧版本读到新文件也只会忽略这两个键
        if not d['reasoning']: d.pop('reasoning')
        if not d['activity']: d.pop('activity')
        return d
    @classmethod
    def from_dict(cls,raw):
        activity=raw.get('activity')
        activity=[str(x) for x in activity] if isinstance(activity,list) else []
        return cls(str(raw.get('role','user')),str(raw.get('content','')),str(raw.get('created_at',utc_now())),str(raw.get('message_id',uuid.uuid4().hex)),str(raw.get('reasoning') or ''),activity)

@dataclass
class ChatSession:
    session_id: str; character_id: str; provider_id: str; system_prompt: str; messages: list[ChatMessage]=field(default_factory=list); created_at: str=field(default_factory=utc_now); updated_at: str=field(default_factory=utc_now); custom_title: str=''; pinned: bool=False
    # D103：DSH 会话投影。非空 = 这条缓存是 DSH 里一条真会话的**本地副本**
    # （`dsh_entry` = 它属于桌宠哪个入口，`dsh_slot` = 它绑在哪个档，侧栏按档
    # 分组、组内按功能名列；`dsh_session_id` = 插件会话映射里的 sessionId）。
    # 空 = DSH 接入前的老本地会话，投影模式下不再列出（文件保留，不删）。
    dsh_session_id: str=''; dsh_entry: str=''; dsh_slot: str=''
    @classmethod
    def create(cls,character_id,provider_id,system_prompt): return cls(uuid.uuid4().hex,character_id,provider_id,system_prompt)
    def to_dict(self):
        data = {'session_id':self.session_id,'character_id':self.character_id,'provider_id':self.provider_id,'system_prompt':self.system_prompt,'created_at':self.created_at,'updated_at':self.updated_at,'title':self.custom_title,'pinned':self.pinned,'messages':[m.to_dict() for m in self.messages]}
        # 空值不落盘：纯本地老会话的文件格式与旧版一致
        if self.dsh_session_id:
            data['dsh_session_id'] = self.dsh_session_id
            data['dsh_entry'] = self.dsh_entry
            data['dsh_slot'] = self.dsh_slot
        return data
    @classmethod
    def from_dict(cls,raw): return cls(str(raw['session_id']),str(raw['character_id']),str(raw.get('provider_id','')),str(raw.get('system_prompt','')),[ChatMessage.from_dict(x) for x in raw.get('messages',[]) if isinstance(x,dict)],str(raw.get('created_at',utc_now())),str(raw.get('updated_at',utc_now())),str(raw.get('title',raw.get('custom_title',''))),bool(raw.get('pinned',False)),str(raw.get('dsh_session_id','') or ''),str(raw.get('dsh_entry','') or ''),str(raw.get('dsh_slot','') or ''))

    @property
    def title(self):
        """Upstream-compatible alias while modern UI keeps custom_title."""
        return self.custom_title

    @title.setter
    def title(self, value):
        self.custom_title = str(value or '')

# keyring 的"没有可用后端"占位实现：**全名精确匹配**，不扫名字子串。
# 扫子串（原来的 `"fail" not in low`）会误杀合法第三方后端——一个名为
# `company.failover.Keyring` 的可写后端会被判成不可用，等于把本来能存凭据的环境
# 判死（astra 第 13 轮）。这类判据只该认 keyring 自己的两个占位类。
_PLACEHOLDER_BACKENDS = frozenset({
    "keyring.backends.fail.Keyring",
    "keyring.backends.null.Keyring",
})


def _is_placeholder_backend(backend) -> bool:
    """这个后端只是"这台机器没有钥匙串"的占位实现（`fail` / `null`）吗？"""
    backend_type = type(backend)
    if f"{backend_type.__module__}.{backend_type.__name__}" in _PLACEHOLDER_BACKENDS:
        return True
    # 全名对不上时再看**类身份**：占位实现可能被继承/包装，或在别的模块路径下重导出。
    # 只比类、不猜名字，所以仍然不会误杀第三方后端。
    for module_name in ("keyring.backends.fail", "keyring.backends.null"):
        try:
            module = importlib.import_module(module_name)
        except Exception:  # noqa: BLE001 - 子系统不在就是"没有可比对的对象"
            continue
        placeholder = getattr(module, "Keyring", None)
        if isinstance(placeholder, type) and isinstance(backend, placeholder):
            return True
    return False


class SecretStore:
    def __init__(self,service_name='dsh-pet-standalone'):
        self.service_name=service_name
        try: import keyring
        except Exception: keyring=None
        self._keyring=keyring
        self._usable=None   # 惰性探测一次（后端在进程生命周期内不会换）

    def _backend_usable(self) -> bool:
        """**后端**真的能用吗（不只是 `import keyring` 成功）。

        模块在、后端不可用时写凭据会失败（`fail` 后端抛 ``NoKeyringError``，
        `null` 后端不抛但什么都不记）：界面说"已保存"、重启后主进程读到空串。
        **这是"读取为空"的成因，不是"服务端拒绝"的成因**——服务端回 401 并显示
        具体 key 尾号，只说明发出去的是非空凭据，具体为什么无效（key 失效 / 填错 /
        provider 不匹配 / 选错了旧的凭据条目）需要另查，别把两者混为一谈。
        """
        if self._keyring is None:
            return False
        try:
            backend = self._keyring.get_keyring()
        except Exception:
            return False
        return not _is_placeholder_backend(backend)

    @property
    def available(self):
        """可用 = 模块在 **且** 后端可用（两者缺一都是"存不了凭据"）。"""
        if self._usable is None:
            self._usable = self._backend_usable()
            if not self._usable:
                logging.getLogger("dsh-pet-standalone").warning(
                    "凭据存储不可用（系统钥匙串没有可用后端）：API Key 只能留在内存里，"
                    "重启后需要重新填写。打包版可能是 keyring 的 Windows 后端依赖"
                    "（pywin32-ctypes / win32ctypes）没随包进来，也可能只是这台机器的"
                    "系统钥匙串没启用/被策略禁用。")
        return self._usable

    def get(self,ref):
        if not self.available or not ref: return ''
        try: return str(self._keyring.get_password(self.service_name,ref) or '')
        except Exception as exc:
            logging.getLogger("dsh-pet-standalone").warning(
                "读取凭据失败（%s）：%s", ref, type(exc).__name__)
            return ''

    def set(self,ref,value):
        if not self.available or not ref: return False
        try: self._keyring.set_password(self.service_name,ref,value); return True
        except Exception as exc:
            # 失败不能静默：界面会显示"已保存"，用户下次启动就发现 Key 没了
            logging.getLogger("dsh-pet-standalone").warning(
                "保存凭据失败（%s）：%s", ref, type(exc).__name__)
            return False

    def delete(self,ref):
        """删除一个凭据条目（用户把连接口令清空时要真的清掉，不能只清内存）。"""
        if not self.available or not ref: return False
        try: self._keyring.delete_password(self.service_name,ref); return True
        except Exception as exc:
            # 条目本来就不存在不算失败（各后端抛的异常类型不同，统一按名字判）
            if type(exc).__name__ in ("PasswordDeleteError", "KeyringError"):
                return True
            logging.getLogger("dsh-pet-standalone").warning(
                "删除凭据失败（%s）：%s", ref, type(exc).__name__)
            return False
