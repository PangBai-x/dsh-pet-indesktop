"""助手回复朗读：把 AI 回复按句滴灌进进程内唯一的音频通道。

设计（与 ``docs/PR-REPORT-CHAT-REPLY-VOICE-2026-10-20.md`` 同源）：

* **一个订阅点**：接 ``ChatService.register_global_finished``（快速对话 / 完整聊天窗
  等入口都经过它），不在各个 UI 里各埋一份——每个入口各埋一份的写法，
  漏一处就是"某个窗口的回复不念"。
* **按句滴灌**：音频通道的待播槽是**深度 1 且新覆盖旧**（为报时设计，见
  ``VoiceChimeService.speak``），因此必须问「现在空闲吗」再发下一句；一次性把三句
  连着 ``speak()`` 进去，前两句会被第三句覆盖，只剩最后一句被念出来。
* **不新起通道**：朗读是这条通道的又一个使用者（报时 / 节日 / 点击自言 / 抽签 /
  待办播报之后），结构上不可能叠音。
* **只念对话**：朗读只消费 ``ChatService`` 的对话产物，不订阅其它内容源
  （音乐歌词链已随 fork D27 整体摘除）。
* **带归属**（fork R24 追加）：队列里的每一句都记着自己属于哪条对话（会话 id，或
  只知道入口时的入口名），送进通道时一并带上——插件据此按那个档的 TTS 链与音色念。
  在此之前自动朗读一律不带归属，插件只能按「未绑档」处理，档里配的 TTS 被整个跳过；
  只有聊天窗里手动点「朗读」那一条路带了会话（D98）。
* **默认关**：关着时不建通道、不订阅、不建定时器（``pet/app.py::_chime_wanted``）。
* **括号舞台指示不念**（fork R32 追加，2026-12-21，配套插件 0.2.5）：括号里是动作与神态，
  不是说出口的话——``clean_for_speech`` 在 markdown 记号处理完之后整段去掉（全角 /
  半角括号都认、嵌套逐层剥、不配对的原样保留；行内代码里的括号不是舞台指示）。文字
  回复照旧带动作，只有「念」这一步不要它。句末标点后面补一个尾巴动作时，断句后它是
  单独一段：以前整段送去合成 = 动作被当成台词念出来，现在清洗阶段就没了。
  与插件两端（``src/tts.ts`` / ``client/speech-text.mjs`` 的 ``stripSpeechActions``）
  逐字同口径：桌宠剥完再切段、插件服务端再兜一层，两头算出的文本相同才命中同一份缓存。

模块顶层**不** import ``pet.chat``：无聊天打包变体里 ``pet.chat`` 不存在，本模块仍须
可 import；订阅那一刻才惰性取 ``ChatService``，取不到就只保留纯文本能力、不订阅。
"""

from __future__ import annotations

import logging
import re
import weakref
from collections import deque
from functools import partial
from typing import Callable, Iterable, NamedTuple

logger = logging.getLogger(__name__)

#: 单句硬上限：边念边等合成（每句一次网络往返），超过这个长度用户会明显感到"卡"，
#: 也不会是自然断句。超长的按标点就近切，切不出来才硬切。
MAX_SENTENCE_CHARS = 80

#: 主人桌宠聊天的来源标识（feed 不带参 = 主人路径，行为与 D67 前逐位一致）。
SOURCE_MAIN = ""
#: 主人路径的队列优先级：与礼物 P0 同级（排序稳定 = 同级 FIFO，先到先念）；
#: 不给它最高位是刻意的——不能让主人的新回复作废已排队的礼物谢礼。
MASTER_PRIORITY = 0
#: 远端来源（live 三窗）未显式给优先级时的兜底 = 弹幕 P2（最低）。
DEFAULT_REMOTE_PRIORITY = 2

#: 排队重试间隔：通道忙（合成在飞 / 正在出声）时多久再问一次。与报时的 20s tick
#: 无关——朗读要尽快接上下一句，但不能空转。
PUMP_INTERVAL_MS = 250

#: 订阅着「回复完成」的**自动**朗读器（弱引用，4.4.69）：语音绑定气泡据此判断
#: 「这条回复会不会真的被念」（:func:`reply_speech_pending`）。只有 :meth:`start`
#: 订阅成功的才登记、:meth:`stop` 即注销——聊天窗那颗 🔊 的**手动**朗读器从不订阅
#: （只在用户点按钮时念），不算数。
_SUBSCRIBED_READERS: "weakref.WeakSet[ChatReplyReader]" = weakref.WeakSet()

_CODE_BLOCK = re.compile(r"```[\s\S]*?```|~~~[\s\S]*?~~~")
_IMAGE = re.compile(r"!\[[^\]]*\]\([^)]*\)")
_LINK = re.compile(r"\[([^\]]+)\]\([^)]*\)")
_INLINE_CODE = re.compile(r"`([^`]*)`")
_HEADING = re.compile(r"^[ \t]{0,3}#{1,6}[ \t]*", re.M)
_QUOTE = re.compile(r"^[ \t]{0,3}>[ \t]?", re.M)
_BULLET = re.compile(r"^[ \t]{0,3}(?:[-*+]|\d{1,2}[.)])[ \t]+", re.M)
_TABLE_RULE = re.compile(r"^[ \t]*\|?[ \t]*:?-{2,}:?[ \t]*(?:\|[ \t]*:?-{2,}:?[ \t]*)+\|?[ \t]*$", re.M)
_EMPHASIS = re.compile(r"\*\*|__|~~|(?<!\*)\*(?!\*)|(?<!_)_(?!_)")
_ANGLE_TAG = re.compile(r"<[^>\n]{1,120}>")
_SPACES = re.compile(r"[ \t]{2,}")
_SENTENCE_SPLIT = re.compile(r"(?<=[。！？!?；;…])")
#: 硬切时的"就近切"位置：逗号、顿号、冒号、破折号、空格。
_SOFT_BREAK = re.compile(r"[，,、：:\u2014\-—\s]")
#: 括号舞台指示（动作 / 神态 / 表情记号，4.4.72）：一段括号连同它前面的空白——全角 / 半角
#: 括号都认，可跨行；内层括号不跨越，由外层循环逐层剥。与插件两端的 ``stripSpeechActions``
#: 逐字同口径（固定向量钉在两边单测里）。
_ACTION_PAREN = re.compile(r"\s*[（(][^（）()]*[）)]")
#: 括号后面不需要空格隔开的字符：中日文 / 韩文 / 全角符号 / 中英文标点 / 各类右括号与右引号。
_NO_SPACE_BEFORE = re.compile(r"[\u3000-\u303f\u4e00-\u9fff\uff00-\uffef\u3040-\u30ff\uac00-\ud7af。，！？、；：…“”‘’「」『』《》【】!?,.;:)\]}>]")
#: 嵌套括号每轮至少消掉一层；上限只防病态输入（正常文本两三轮就收敛）。
_ACTION_STRIP_MAX_ROUNDS = 16
#: 行内代码的占位符：剥括号期间替代码内容占位（代码里的括号不是舞台指示）。
_CODE_SLOT = re.compile("\x00(\\d+)\x00")


def _drop_action(source: str, match: re.Match[str]) -> str:
    """一段括号替换成什么：连同括号前的空白一起删；括号后面紧跟英文单词时补回一个
    空格（``Hello (waving) world`` → ``Hello world``），其余位置不留空隙。"""
    after = source[match.end():match.end() + 1]
    if after == "" or after.isspace() or _NO_SPACE_BEFORE.match(after):
        return ""
    return " "


def strip_actions(text: str) -> str:
    """去掉括号里的内容（动作 / 神态），只留说出口的话。

    嵌套括号由内向外逐层剥；**不配对的括号原样保留**（不替模型补全）；方头括号【】
    群里常用来写小标题，不是舞台指示，不动。与插件两端（pet-suite ``src/tts.ts`` /
    ``client/speech-text.mjs`` 的 ``stripSpeechActions``）逐字同口径：桌宠剥完再切段、
    插件服务端再兜一层，两头算出的文本相同才会命中同一份内容哈希缓存。
    """
    result = str(text or "")
    for _ in range(_ACTION_STRIP_MAX_ROUNDS):
        stripped = _ACTION_PAREN.sub(partial(_drop_action, result), result)
        if stripped == result:
            break
        result = stripped
    return result


def _stash_inline_code(text: str) -> tuple[str, list[str]]:
    """行内代码先摘出去（占位符），剥完括号再放回：代码里的括号不是舞台指示。"""
    spans: list[str] = []

    def _stash(match: re.Match[str]) -> str:
        spans.append(match.group(1))
        return f"\x00{len(spans) - 1}\x00"

    return _INLINE_CODE.sub(_stash, text), spans


def _restore_inline_code(text: str, spans: list[str]) -> str:
    if not spans:
        return text
    return _CODE_SLOT.sub(lambda match: spans[int(match.group(1))] if int(match.group(1)) < len(spans) else "", text)


def clean_for_speech(text: str) -> str:
    """把一段 markdown 回复清成"能念"的纯文本。

    去代码块（留「代码略」占位：不念代码本身，但要让听的人知道这里跳过了东西）、
    图片、链接目标（保留链接文字）、标题/引用/列表记号、表格分隔线、强调记号、
    行内反引号、尖括号标签；**括号里的动作 / 神态整段去掉**（:func:`strip_actions`，
    行内代码里的括号不算）；保留正文里的中文标点，供 ``split_sentences`` 断句。
    """
    if not text:
        return ""
    result = _CODE_BLOCK.sub(" 代码略 ", text)
    result = _IMAGE.sub(" ", result)
    result = _LINK.sub(r"\1", result)
    result, code_spans = _stash_inline_code(result)
    result = _TABLE_RULE.sub("", result)
    result = _HEADING.sub("", result)
    result = _QUOTE.sub("", result)
    result = _BULLET.sub("", result)
    result = _EMPHASIS.sub("", result)
    result = _ANGLE_TAG.sub(" ", result)
    result = strip_actions(result)
    result = _restore_inline_code(result, code_spans)
    lines = []
    for line in result.splitlines():
        collapsed = _SPACES.sub(" ", line).strip()
        if collapsed:
            lines.append(collapsed)
    return "\n".join(lines).strip()


def _hard_split(piece: str, max_chars: int) -> Iterable[str]:
    """把超长的一段按就近标点切开，切不出来才硬切。"""
    while len(piece) > max_chars:
        window = piece[:max_chars]
        cut = None
        for match in _SOFT_BREAK.finditer(window):
            cut = match.end()
        if cut is None or cut < max_chars // 3:
            cut = max_chars
        chunk = piece[:cut].strip()
        if chunk:
            yield chunk
        piece = piece[cut:].strip()
    if piece:
        yield piece


def split_sentences(text: str, *, max_chars: int = MAX_SENTENCE_CHARS) -> list[str]:
    """按句末标点切句；单句超过 ``max_chars`` 再按就近标点（或硬切）拆。

    输入应当是 ``clean_for_speech`` 处理过的文本；纯空白与纯标点的碎片会被丢掉，
    免得把空串送进合成、白跑一次网络往返。括号里的动作在清洗阶段已经没了——句末标点
    后面单独成段的动作（``……（尾巴卷起来夹住自己）``）因此不再占段，整条都是动作的
    回复返回空列表（不会出声）。
    """
    cleaned = clean_for_speech(text)
    if not cleaned:
        return []
    sentences: list[str] = []
    for raw in _SENTENCE_SPLIT.split(cleaned):
        for paragraph in raw.splitlines():
            piece = paragraph.strip()
            if not piece:
                continue
            if not any(ch.isalnum() for ch in piece):
                # 只有标点/装饰字符（例如单独一个"。"或"---"）：不念。
                continue
            for chunk in _hard_split(piece, max_chars):
                sentences.append(chunk)
    return sentences


def notify_reply_finished(text: str, *, entry: str = "") -> None:
    """把**视觉管线**产出的 AI 回复（识屏问答 / 看看屏幕）送进同一个完成订阅。

    这两条路不走 ``ChatService.send()``（它们直接调 ``pet/vision.py``），但用户眼里
    同样是「AI 回复」——「念出回复」必须对它们一视同仁。本模块顶层不 import
    ``pet.chat``（无聊天变体仍须可 import），所以这里惰性取；取不到（无聊天构建）
    就静默跳过：没有聊天能力时本来也没有朗读订阅者。

    ``entry`` 是这条回复所属的入口（``pet-shot`` / ``pet-screen``）：视觉管线自己
    建 provider、会话 id 不外露，所以调用方给入口名，插件按它当前绑定的档念。
    """
    body = str(text or "").strip()
    if not body:
        return
    try:
        from .chat.service import ChatService
    except Exception:
        return
    ChatService.notify_global_finished(body, entry=str(entry or ""))


class _QueuedSentence(NamedTuple):
    """队列元素：句子带来源与优先级（D67 live 多源共队的数据面）。

    ``session_id`` / ``entry`` 是这一句的**归属**（R24 追加）：它属于哪条对话，念的
    时候就按那条对话所属档的 TTS 配置。来源（``source``）只管排队与替换，不等于
    归属——同一个来源（如 ``proactive:*``）在不同档的对话里音色可以不同。
    """

    source: str
    priority: int
    text: str
    session_id: str = ""
    entry: str = ""


class ChatReplyReader:
    """把一条条 AI 回复拆成句子，串行送进音频通道。

    依赖全部是注入的，方便测试在不建 Qt 通道的前提下验证"滴灌顺序 / 不丢队列 /
    新覆盖旧"：

    * ``speak(sentence) -> bool``：送一句进通道（实现里就是
      ``VoiceChimeService.speak(..., respect_quiet=False)``）；
    * ``speak_scoped(sentence, session_id, entry) -> bool``（可选）：句子带归属时改走
      它——把「属于哪条对话」一起交给通道，插件才知道按哪个档的 TTS 链念。没注入
      就退回 ``speak(sentence)``（旧注入 / 只关心滴灌顺序的测试）；
    * ``channel_idle() -> bool``：通道此刻是否真空闲（``VoiceChimeService.channel_idle``）；
    * ``enabled() -> bool``：每次动作都现读配置（热开关，不必重建对象）；
    * ``schedule(ms, fn)``：延迟回调，默认走 ``QTimer.singleShot``，测试可注入假时钟。
    """

    def __init__(
        self,
        *,
        speak: Callable[[str], bool],
        channel_idle: Callable[[], bool],
        enabled: Callable[[], bool],
        schedule: Callable[[int, Callable[[], None]], None] | None = None,
        interval_ms: int = PUMP_INTERVAL_MS,
        max_chars: int = MAX_SENTENCE_CHARS,
        speak_scoped: Callable[[str, str, str], bool] | None = None,
    ) -> None:
        self._speak = speak
        self._speak_scoped = speak_scoped
        self._channel_idle = channel_idle
        self._enabled_source = enabled
        self._schedule_impl = schedule or self._qt_schedule
        self._interval_ms = interval_ms
        self._max_chars = max_chars
        self._queue: deque[_QueuedSentence] = deque()
        self._subscribed = False
        self._pump_scheduled = False
        self._generation = 0

    # ---------------------------------------------------------------- 状态
    @property
    def enabled(self) -> bool:
        """配置现值（热读）。读不到就当关着：朗读是主动打扰型功能。"""
        try:
            return bool(self._enabled_source())
        except Exception:
            logger.exception("读取「助手回复朗读」开关失败，按关闭处理")
            return False

    @property
    def pending(self) -> int:
        """队列里还没送出去的句子数（测试与探针用）。"""
        return len(self._queue)

    @property
    def subscribed(self) -> bool:
        return self._subscribed

    # ---------------------------------------------------------------- 生命周期
    def start(self) -> bool:
        """订阅进程级「回复完成」。返回是否本次真的订阅上了（幂等）。"""
        if self._subscribed:
            return False
        service = self._chat_service()
        if service is None:
            logger.info("没有聊天模块（无聊天打包变体），助手回复朗读不订阅")
            return False
        service.register_global_finished(self.feed)
        self._subscribed = True
        _SUBSCRIBED_READERS.add(self)
        return True

    def stop(self) -> None:
        """退订并清空队列。``generation`` 让还在飞的延迟回调自动作废。"""
        self._generation += 1
        self._pump_scheduled = False
        _SUBSCRIBED_READERS.discard(self)
        if self._subscribed:
            service = self._chat_service()
            if service is not None:
                try:
                    service.unregister_global_finished(self.feed)
                except Exception:
                    logger.exception("退订「助手回复朗读」失败")
        self._subscribed = False
        self._queue.clear()

    # ---------------------------------------------------------------- 数据流
    def feed(
        self,
        text: str,
        *,
        source: str = SOURCE_MAIN,
        priority: int | None = None,
        session_id: str = "",
        entry: str = "",
    ) -> None:
        """收到一条完整回复：拆句、替换**同源**未播句、按优先级入队、开始念。

        ``session_id`` / ``entry`` 是这条回复的归属（见 ``_QueuedSentence``）：有会话
        带会话，只知道入口的带入口。随每一句入队，念的时候交给 ``speak_scoped``。

        主人桌宠聊天路径（不带参）：队列里只有主人句子时整队替换 = 与 D67 前行为
        逐位一致（回归锁）；live 来源（D67，§14.3 item5 裁定 3）：

        * 跨源按优先级共存（礼物 P0 > 主人 > 弹幕 P2），同一优先级保持先到先念；
        * 同源连发替换**该源**未播句，绝不作废更高优先级的排队；
        * 正在播的句子不打断（``pump`` 通道空闲才送下一句，既有语义）。
        """
        if not self.enabled:
            return
        sentences = split_sentences(text, max_chars=self._max_chars)
        if not sentences:
            return
        if source == SOURCE_MAIN:
            effective_priority = MASTER_PRIORITY if priority is None else int(priority)
        elif priority is None:
            effective_priority = DEFAULT_REMOTE_PRIORITY
        else:
            effective_priority = int(priority)
        # 只替换同源的未播句：主人新回复作废主人旧排队；live 同窗连发作废同窗旧排队。
        kept = [item for item in self._queue if item.source != source]
        replacement = [
            _QueuedSentence(source=source, priority=effective_priority, text=sentence,
                            session_id=str(session_id or ""), entry=str(entry or ""))
            for sentence in sentences
        ]
        # 稳定排序：同级保持原相对顺序（先到先念），跨源按优先级穿插。
        merged = sorted(kept + replacement, key=lambda item: item.priority)
        self._queue.clear()
        self._queue.extend(merged)
        self.pump()

    def pump(self) -> None:
        """通道空闲就送下一句；忙就排一次重试。"""
        self._pump_scheduled = False
        if not self.enabled:
            self._queue.clear()
            return
        if not self._queue:
            return
        if not self._channel_idle():
            self._schedule_pump()
            return
        sentence = self._queue.popleft()
        try:
            self._speak_sentence(sentence)
        except Exception:
            logger.exception("送朗读句失败：%s", sentence.text[:20])
        if self._queue:
            self._schedule_pump()

    # ---------------------------------------------------------------- 内部
    def _speak_sentence(self, sentence: _QueuedSentence) -> None:
        """送一句：带归属的走 ``speak_scoped``，其余（以及没注入时的兜底）走 ``speak``。"""
        scoped = self._speak_scoped
        if scoped is not None and (sentence.session_id or sentence.entry):
            scoped(sentence.text, sentence.session_id, sentence.entry)
            return
        self._speak(sentence.text)

    def _schedule_pump(self) -> None:
        if self._pump_scheduled:
            return
        self._pump_scheduled = True
        generation = self._generation
        self._schedule_impl(self._interval_ms, lambda: self._pump_if_current(generation))

    def _pump_if_current(self, generation: int) -> None:
        if generation != self._generation:
            return
        self.pump()

    @staticmethod
    def _chat_service():
        """惰性取 ``ChatService``；无聊天变体或无 Qt 时返回 None（不订阅）。"""
        try:
            from .chat.service import ChatService
        except Exception:
            return None
        return ChatService

    @staticmethod
    def _qt_schedule(ms: int, fn: Callable[[], None]) -> None:
        from PySide6.QtCore import QTimer

        QTimer.singleShot(int(ms), fn)


def reader_will_speak(reader, text: str) -> bool:
    """**这个**朗读器会不会把这段文本念出来：在、开着、拆得出句子。

    给「投喂目标就是它」的出口用（直播回复 / 主动消息直接 ``feed`` 壳上那个朗读器）。
    """
    if reader is None or not split_sentences(str(text or "")):
        return False
    try:
        return bool(reader.enabled)
    except Exception:  # noqa: BLE001 —— 读不了开关的替身按不念处理
        return False


def reply_speech_pending(text: str) -> bool:
    """这条回复会不会被**自动**朗读出来（语音绑定气泡的判据，4.4.69）。

    有订阅着的自动朗读器、「念出回复」开着、文本拆得出句子，三者都成立才算。
    此前各出口只看配置键：``voice`` 模块没激活时配置是开的、朗读器却不存在，
    气泡照样去等一个永远不会来的「念完了」。不出声的回复就该按普通定时气泡走。

    **手动朗读器不算**（2026-12-19 推送后自查发现的回归）：聊天窗的 🔊 朗读器
    随窗口常驻且「永远启用」（用户点了就是要念），但只在按钮被点时才念。判据若
    看的是「任何在用的朗读器」，默认配置（「念出回复」关着）下只要聊天窗开着，
    每条回复的气泡都会被绑去等一个不会来的「念完了」。所以只认订阅了「回复完成」
    的自动朗读器（:data:`_SUBSCRIBED_READERS`）。
    """
    if not split_sentences(str(text or "")):
        return False
    for reader in list(_SUBSCRIBED_READERS):
        if reader_will_speak(reader, text):
            return True
    return False
