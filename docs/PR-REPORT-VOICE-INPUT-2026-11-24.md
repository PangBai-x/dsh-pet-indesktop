# PR 报告 · 语音输入（M3.3 桌宠侧，D17 / whale.4）

- 日期：2026-11-24
- 版本：`4.4.0-whale.4`
- 前置：D33（插件侧 `/pet/v1/sessions/{id}/voice` + `/pet/v1/stt` + SttProvider 主备链）、
  D17 三热键定稿、D32（附件通道桌宠侧）
- 台账：[docs/fork-deltas.md](../docs/fork-deltas.md) D34

## 一、修改文件说明（16 文件 + 2 个测试文件）

| 文件 | 变更 |
|---|---|
| `pet/voice_input.py` | **新增**：`pcm_to_wav` / `VoiceStateMachine` / `VoiceRecorder`（`QAudioSource` push 接缝，60s 上限，暂停钩子）/ `VoiceInputController`（三热键编排、截图、SSE 发送、气泡/朗读、失败回 pending） |
| `pet/chat/dsh_backend.py` | `send_voice()`（JSON+base64 → `/voice`，截图同条）+ `_consume_sse()`（与 `stream` 共用消费环） |
| `pet/hotkeys.py` | ACTIONS/ACTION_LABELS + 语音三动作（`voice_record`/`voice_send`/`voice_capture_send`） |
| `pet/hotkey_spec.py` | 裸 F1..F24 放行（D17）；裸字母/数字/其它命名键仍拒；`canonical` 零修饰只对 F 区 |
| `pet/settings_hotkeys.py` | `chord_to_text` 裸 F 放行；三条无黑话 hint |
| `pet/config.py` | 三键默认 `F9`/`F10`/`F11`；合并白名单 + 归一化循环 |
| `pet/features.py` | `voice_input` FeatureSpec（声音组、batch 3、requires chat、MENU_LESS）+ `MIGRATION_BASELINE` |
| `pet/voice/chime_service.py` | `pause_for_recording` / `resume_after_recording`（录音期间全闸静音，含交互应答）+ 类级默认 |
| `pet/app.py` | `_VOICE_HOTKEY_ACTIONS` 双守；空值不进绑定表；三回调 + 懒建控制器 + provider/截图/朗读/气泡接线；退出 `shutdown()` |
| `pet/__init__.py` | `4.4.0-whale.4` |
| `tests/test_voice_input.py` | **新增** 20 条（WAV 头 / 状态机 / 录音器 / 控制器） |
| `tests/test_hotkeys.py` | +9（裸 F 解析与拒绝面、canonical、normalize、ACTIONS、apply 全链、默认值、录入框） |
| `tests/test_chat_dsh_backend.py` | +6（send_voice 端到端/截图/HTTP 错误/SSE error/空音频/断流） |
| `tests/test_feature_modules_gating.py` | +1（voice_input 停用不注册不吞键）+ 既有视觉用例同步 |
| `tests/test_features.py` / `test_settings_features.py` / `test_config_schema.py` | 清单/快照同步（16 模块、三新键） |

## 二、性能分析与验证（三份证据）

性能：本次改动全在交互路径（热键按下时一次状态机裁决；录音器只做字节拼接与
一次 `QAudioSource.stop()`），无新增轮询/定时器/常驻线程；单测总耗时 < 1s，
受影响面 51s 内跑完。启动期 `import pet.app` 无新增重型依赖（QtMultimedia 惰性）。

### 1. 单测（新增 + 受影响面）

```
tests/test_voice_input.py ........................ 20 passed
tests/test_hotkeys.py + test_chat_dsh_backend.py + test_voice_input.py   125 passed
受影响面（features/feature_activation/settings_features/config_schema/
          voice_chime_service/settings_copy_lint/hotkeys/dsh_backend/voice_input）  286 passed
ruff check（pet/ 全包 + 改动测试）  All checks passed
```

### 2. 全量回归（拆分跑法，规避上游 `test_chat_themes` 的 SessionWriter 环境性 flake）

```
pytest tests/ -q --ignore=tests/test_chat_themes.py   8656 passed, 16 skipped (23m40s)
pytest tests/test_chat_themes.py -q                     20 passed
合计 8676 passed / 0 failed / 16 skipped
```

基线（D29 修零后）为 0 failed；本次**零新增失败**。

### 3. 活宿主端到端（pet-probe profile，127.0.0.1:3080）

```
DshProvider.health()                     → {ok: true, coreReady: true, auth.mode: token}
DshProvider.resolve_session()            → session-55e3af83…（复用 pet-ai 真实会话）
DshProvider.send_voice(hello.wav, None)  → DshBackendError:
  DSH /pet/v1/sessions/<sid>/voice HTTP 503:
  {"code":"stt-unavailable","message":"STT 未配置：设置页里配置至少一个识别供应商…"}
```

即：录音 wav（197KB，SAPI 16k mono）→ 会话解析 → 插件路由 → **显式中文错误原样冒泡**
（红线 7）。STT 供应商活测（MiMo）待 `XIAOMI_API_KEY`（设计稿 §17-24）。

## 三、纪律核对

- `feature_activation` 门控：`voice_input` 模块停用 → 三热键**不注册**（不吞键）+
  回调早退双守，有测试钉住。
- 测试先行：`tests/test_voice_input.py` 与 `test_chat_dsh_backend.py` 的 `send_voice`
  用例先写后实现（实现期修正了 3 处真实设计问题：上限夹紧吞掉小值、截图应先于
  provider 创建、`_provider` 属性名冲突）。
- 失败显式（红线 7）：设备占用/错误、DSH 未连接、截图失败、STT 失败全部冒泡；
  发送失败回 pending 音频保留可重试；空音频不出网。
- AI 配置归属（红线 8）：桌宠不存任何 STT 供应商凭据，只读 `chat_settings().dsh`
  连接面。
- 默认安全：既有三热键默认仍不绑；语音三件套默认 F 区（吞键代价在设计稿 D17
  显式接受并写进设置页 hint）；60s 上限自动停；录音期间 TTS 静音。**（whale.5 已改版：
  上限可调且到上限整段取消丢弃，见 [VOICE-CANCEL 报告](PR-REPORT-VOICE-CANCEL-2026-11-24.md)。）**

## 四、实机运行记录与已知边界

1. **真实麦克风采集**：`QAudioSource` 在 `offscreen` 无设备，单测全走注入替身；
   带窗 GUI 实机点按随 M3 验收（设计稿 §17-20）。
2. **热键吞键实测**：`RegisterHotKey` 裸 F9/F10/F11 的真实占用与吞键表现需实机确认
   （`FakeUser32` 只覆盖注册/派发逻辑）。
3. **MiMo STT 活测**：插件侧链路已通，供应商真识别待 key（§17-24）。
4. **打包收集**：`scripts/build_onedir.ps1` 既有 `--collect-all PySide6.QtMultimedia`
   已覆盖 `QAudioSource`；`slim_bundle.py` 保留 `Qt6Multimedia.dll` 与 multimedia
   插件，未改动。
