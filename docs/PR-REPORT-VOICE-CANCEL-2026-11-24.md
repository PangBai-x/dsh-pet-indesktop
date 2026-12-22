# PR 报告 · 语音输入交互改版（F9 取消 / 发送判定结束 / 气泡常驻 / 上限可调且到顶整段取消，whale.5）

- 日期：2026-11-24
- 版本：`4.4.0-whale.5`
- 前置：D34（whale.4 语音输入三热键）+ D33（插件 `/voice` + `/stt`）
- 台账：[docs/fork-deltas.md](../docs/fork-deltas.md) D37

## 一、修改文件说明（6 文件 + 3 测试文件）

| 文件 | 变更 |
|---|---|
| `pet/voice_input.py` | 状态机：RECORDING 下 `toggle` → **取消（IDLE + "cancel"）**；`send`/`capture_send` 在 RECORDING → "stop_send"/"stop_capture_send"。录音器新增 `cancel()`（停设备、丢字节、不发 stopped、恢复 TTS）；`shutdown()` 改走 cancel；**到上限改走 `cancel()` + `auto_cancelled` 信号（整段丢弃，不截断、不进待发送）**。控制器：发送前同步结束录音收 wav（`_finish_recording_for_send`）；新增 `bubble_hold` 注入（录音气泡常驻）；`_on_recorder_auto_cancelled` 回 idle + 显式气泡；`set_max_seconds()` 支持外部保存热更新；录音提示写实际上限值。 |
| `pet/app.py` | `_voice_bubble_hold()`（时长 = 配置上限 + 5s；取消/发送/到上限由普通气泡替换收尾）；控制器 `max_seconds` 读配置；外部保存链热更新上限（`set_max_seconds`，下次录音生效）；三热键 docstring 同步。 |
| `pet/settings_hotkeys.py` | 三条 hint 同步（F9 取消丢弃、发送键结束录音），无黑话；新增「录音上限」SpinBox 行（10–240 秒，默认 60，到上限整段取消）与保存链。 |
| `pet/config.py` | `voice_input_max_seconds`：默认 60，白名单/归一化/`set()` 夹紧 10–240（240s ≈7.68MB < 插件 8MB）。 |
| `pet/features.py` | 功能卡片描述同步（F9 开始/再按取消；发送键结束录音；去掉实现术语）。 |
| `pet/__init__.py` | `4.4.0-whale.5`。 |
| `tests/test_voice_input.py` | 状态机 4 条重写；录音器 +2（cancel 整段丢弃/幂等、到上限整段取消）；控制器 +13（录音中 F10/F11 结束并发送、F9 取消、常驻气泡、配置上限写提示、到上限取消丢弃→发送键无事可做、覆盖重录、发送中守卫）。 |
| `tests/test_config_schema.py` | 快照 +1 键；新增默认/脏值/越界/set 归一化 6 条。 |
| `tests/test_hotkeys.py` | 行装配用例扩为「三热键 + 录音上限」：行存在、范围 10–240、默认 60、保存 120 落盘。 |

## 二、性能分析与验证（三份证据）

性能：取消路径只多一次 `QAudioSource.stop()` + 清空 PCM，与原有停止路径同阶；
到上限取消不保留音频（内存占用更低）；气泡常驻为一次 `show_bubble`，无定时器/
轮询新增；上限读取为一次 `config.get`。全量回归拆分跑法 **8694 passed / 0 failed**。

### 1. 单测 + 受影响面

```
tests/test_voice_input.py                              28 passed
受影响面（voice_input/hotkeys/feature_modules_gating/features/
          settings_features/config_schema/settings_copy_lint/
          settings_default_marks/settings_page_guide） 347 passed
ruff check（pet/ + 改动测试）                          All checks passed
```

### 2. 全量回归（拆分跑法，清空本机代理变量后）

```
pytest tests/ -q --ignore=tests/test_chat_themes.py    8674 passed, 16 skipped (19m25s)
pytest tests/test_chat_themes.py -q                    20 passed
合计 8694 passed / 0 failed / 16 skipped
```

> 首次全量跑出现 27 条 localhost fake-server 失败，复跑确认是本机 shell 的
> `http_proxy` 把 `127.0.0.1` 请求也送代理（503）；清代理后该 27 条全绿。

### 3. 设置页 + Web 端

```
离屏渲染「互动 · 快捷键」页（1100×760）：新增「录音上限 60 秒」行在位、
  与三条语音热键同组，无遮挡/裁切；保存链 120 秒 round-trip 落盘（单测）。
真浏览器（pet-probe :3080）+ getUserMedia/MediaRecorder 替身：
  录音中 [data-pet-voice-cancel] 出现且可见，麦克风键 "⏺ 0:00"，fetch 0
  点击 ✕ → 取消按钮消失、麦克风键回 "🎤"、fetch 仍 0（未发 /pet/v1/stt）
  加速 60s 定时器 → 到上限：回 "🎤"、fetch 0、状态行「录音超过上限（60 秒），
  已取消并丢弃」（不转写、不截断保留）
```

## 三、实机运行记录与待实机

已实机：用户在源码桌宠上跑通 M3.3/M3.4 基础语音链路（录音→发送→402 显式报错）。
待实机：真实麦克风 + RegisterHotKey 吞键按 §17-20 点按（F9 开始→取消；
F10/F11 录音中结束并发送；气泡常驻到结果提示；把「录音上限」调到 120 秒复测）。