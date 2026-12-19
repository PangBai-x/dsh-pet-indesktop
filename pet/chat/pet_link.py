from __future__ import annotations


class PetChatLink:
    def __init__(self, pet_window=None):
        self.pet_window = pet_window

    def set_window(self, w):
        self.pet_window = w

    def _notify(self, state, text=''):
        if self.pet_window and hasattr(self.pet_window, 'set_chat_status'):
            self.pet_window.set_chat_status(state, text)

    def thinking(self, text='正在想怎么回答…'):
        self._notify('thinking', text)

    def streaming(self, text):
        self._notify('streaming', text[:60])

    def success(self):
        self._notify('success', '')

    def reply(self, text, *, speech_pending: bool = False):
        """回复上屏到桌宠头顶；开了朗读就与语音绑定（念完才收、期间不可互动）。

        4.4.69：此前回复只在流式阶段冒一个 2.2s 的状态泡（截 60 字），
        语音还在念气泡就没了——与点击自言自语「语音念完气泡才消失」的规则
        不一致。现在回复全文上屏；``speech_pending`` 时交给
        ``window_alerts.show_speech_bound_bubble``（最后一句念完才收）。
        """
        text = str(text or '').strip()
        if not text or not self.pet_window:
            return False
        if speech_pending:
            from .. import window_alerts
            if window_alerts.show_speech_bound_bubble(
                    self.pet_window, text, speech_pending=True):
                return True
        shower = getattr(self.pet_window, 'show_bubble', None)
        if not callable(shower):
            return False
        try:
            return bool(shower(text, duration_ms=max(4000, min(20000, 4000 + len(text) * 150))))
        except Exception:
            return False

    def error(self, text):
        self._notify('error', text[:80])
