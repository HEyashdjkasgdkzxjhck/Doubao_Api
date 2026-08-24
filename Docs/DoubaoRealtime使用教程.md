# DoubaoRealtime 详细使用教程

## 1. 概述

`DoubaoRealtime` 是 Unreal Engine 5.6 Runtime C++ 插件（源码同时兼容 UE 5.7），通过 UE 原生 `WebSockets`、`AudioCapture` 和 `USoundWaveProcedural` 实现豆包实时语音对话。

插件不依赖：

- 项目自定义 C++ 模块。
- `/Game/` 下的 Blueprint、Widget、SoundWave 或输入资产。
- VaRest、FFmpeg、Opus 或第三方 WebSocket 库。

因此可以单独复制 `Plugins/DoubaoRealtime` 到其他 UE 5.6 或 UE 5.7 C++ 项目。

## 2. 环境要求

- Windows 10/11。
- Unreal Engine 5.6（也支持 UE 5.7）。
- Visual Studio 2022，安装 **Desktop development with C++** 和 **Game development with C++** workload。
- Windows 设置中允许桌面应用访问麦克风。
- 可用的火山引擎豆包 Realtime Dialogue 应用与凭证。

## 3. 获取和编译项目

```powershell
git clone --branch agent/fix-ptt-auto-interrupt --single-branch https://github.com/HEyashdjkasgdkzxjhck/Doubao_Api.git
cd Doubao_Api
```

右键 `DouBao_Api.uproject` 选择 **Generate Visual Studio project files**，然后编译：

```powershell
& "E:\Program Files\Epic Games\UE_5.6\Engine\Build\BatchFiles\Build.bat" `
  DouBao_ApiEditor Win64 Development `
  -Project="$PWD\DouBao_Api.uproject" `
  -WaitMutex -NoHotReload
```

如果 UE 安装在其他目录，请替换 `Build.bat` 路径。编译时若提示 Live Coding 正在运行，请关闭编辑器后重试。

如果要安装到另一个项目，不要把整个仓库放进目标项目的 `Plugins` 文件夹。只复制本仓库的
`Plugins/DoubaoRealtime`，确保目标路径最终为：

```text
你的项目/Plugins/DoubaoRealtime/DoubaoRealtime.uplugin
```

## 4. 启用插件

1. 打开 **Edit > Plugins**。
2. 搜索 **Doubao Realtime** 并启用。
3. 确认 UE 官方 **Audio Capture** 插件已启用。
4. 根据提示重启编辑器。

## 5. 配置火山引擎参数

打开 **Project Settings > Plugins > Doubao Realtime**。

### Connection / Authentication

| 字段 | 用途 |
|---|---|
| Endpoint | Realtime Dialogue WebSocket 地址，通常保持默认值 |
| App ID | 火山引擎应用 ID |
| Access Key | 访问密钥，属于敏感信息 |
| Resource ID | 对话资源 ID，默认 `volc.speech.dialog` |
| App Key | 对话服务 App Key |

### Dialogue

| 字段 | 用途 |
|---|---|
| Model | O2.0 模型，默认 `1.2.1.1` |
| Speaker | TTS 音色 |
| Input Mode | `PushToTalk` 或 `ServerVAD` |
| Bot Name | 机器人显示名称 |
| System Role | 系统角色描述 |
| Speaking Style | 回答风格 |

### Audio / Recovery

- Output Sample Rate：TTS 输出采样率，默认 24000 Hz。
- Speech Rate / Loudness Rate：TTS 语速和响度。
- Max Reconnect Attempts：意外断线最大重连次数。
- Reconnect Delay：重连延迟秒数。
- ASR Completion Watchdog：等待 Event 459 的超时时间，默认 8 秒。
- Session Recovery Grace / Timeout：ASR 超时后的 Session 恢复宽限期和等待期，默认 1.5 / 4 秒。
- Max Automatic Recovery Attempts：自动恢复最多 2 次，先复用 WebSocket 重建 Session，失败后升级 WebSocket Recovery。

> 仓库中凭证为空。填写后不要把包含真实凭证的 `Config/DefaultGame.ini` 提交到公开仓库。

## 6. Blueprint 初始化

在 GameInstance、PlayerController 或其他拥有稳定生命周期的 Blueprint 中：

```text
Event BeginPlay
  → Get Doubao Realtime Subsystem
  → 保存为变量
  → 绑定 OnStateChanged / OnError / OnConnectionStarted / OnSessionStarted
  → Connect
```

`OnConnectionStarted` 中：

```text
OnConnectionStarted
  → StartSession
```

`OnSessionStarted` 表示会话可用；不要在该事件前发送文本或麦克风数据。

## 7. Push-To-Talk

UI 按钮必须使用 `Pressed` / `Released`，不要只使用 `Clicked`：

```text
Button.Pressed
  → StartTalking

Button.Released
  → StopTalking
```

StartTalking 链路：

```text
Windows AudioCapture Float32
  → 多声道混合为 Mono
  → 线性重采样到 16000 Hz
  → PCM16 Little Endian
  → 320 samples / 640 bytes
  → Event 200 Audio-only Request
```

StopTalking 会先停止采集，排空已形成的完整音频包，再发送 Event 400 EndASR。

Push-To-Talk 具有 C++ 内置最短录音保护，默认 `MinPushToTalkDurationSeconds=1.0` 秒（限制范围 0.2～2.0 秒）。如果用户只快速点击 0.05～0.10 秒，`StopTalking` 不会立即发送 Event 400，而是继续保持 AudioCapture 和 Event 200 上传，直到达到最短时长后再发送一次 Event 400。等待期间再次 `StartTalking` 会被拒绝，避免两个 ASR Turn 重叠。

## 8. 文本、RAG 和中断

- `SendTextQuery(Text)`：发送 Event 501，适合不使用麦克风的调试。
- `SendRAGText(ExternalRAG)`：发送 Event 502，将外部业务查询结果交给模型口语化输出。
- `SayHello()`：请求服务端主动问候。
- `InterruptResponse()`：立即停止本地 TTS，清空待播 PCM，然后发送 Event 515。

## 9. Blueprint 事件

| 事件 | 用途 |
|---|---|
| OnWebSocketConnected | WebSocket 握手成功，尚不等于 ConnectionStarted |
| OnConnectionStarted / Failed | 豆包 Connection 结果 |
| OnSessionStarted / Finished / Failed | 会话生命周期 |
| OnSessionRecovering / Recovered / RecoveryFailed | ASR 超时后的恢复生命周期 |
| OnASRStarted / Text / Ended | 语音识别状态、实时文本和服务端识别结束 |
| OnASRCompleted | Event 459 到达时广播一次的完整用户语句 |
| OnChatText | Event 550 的 AI 流式文本分片，用于实时字幕或打字机效果 |
| OnChatCompleted | Event 559 到达时，按 ReplyID 聚合的完整一轮 AI 回复 |
| OnTTSStarted / Sentence / Ended | TTS 状态和句子信息 |
| OnInterrupted | ClientInterrupt 已发送 |
| OnUsage | Token 使用量 |
| OnError | 结构化错误 |
| OnStateChanged | 连接/会话状态变化 |

`OnChatText` 保持每个 Event 550 立即广播，插件不会为分片自动添加空格、换行或标点。
`OnChatCompleted` 仅在有效 Event 559 时广播，适合最终 UI、聊天历史、日志和 RAG 记录。
被 `InterruptResponse` 或 Push-To-Talk 自动打断的未完成回复会被清理，其延迟到达的 550/559 也会被忽略，不会触发正常 `OnChatCompleted`。

ASR 事件的推荐用法：

```text
OnASRText
  → 实时字幕 / 打字机效果

OnASRCompleted
  → Break Doubao ASR Result
  → Text
  → 添加一条最终用户消息
```

`OnASRText` 对每个 Event 451 立即广播，适合显示逐次修正的识别结果。`OnASRCompleted` 在 Event 459 时只广播一次：优先使用最后一个 `is_interim=false` 文本；如果没有 final 结果，则使用最后一个 interim 文本。ASR 文本按最新修正结果保存，不会把多个 451 文本直接拼接。没有有效识别文本时也会广播空结果，表示这一轮 ASR 已结束；重复的 Event 459 不会重复广播。

## 10. 状态机

```text
Disconnected
  → WebSocketConnecting
  → WebSocketConnected
  → ConnectionStarting
  → ConnectionStarted
  → SessionStarting
  → SessionActive
  → SessionFinishing
  → ConnectionStarted
```

只有 `SessionActive` 状态允许 PTT、文本、RAG、SayHello 和 Interrupt。

## 11. 麦克风调试日志

按住 PTT 至少 3 秒，正常日志应包含：

```text
StartTalking Enter ... InputMode=push_to_talk
AudioCapture Device Name=...
Talking=false -> true AudioUploadEnabled=true
Microphone 1s Stats CapturedFrames=...
PCMBytesGenerated=...
PacketsQueued=...
PacketsDequeued=...
PacketsSent=...
Audio TaskRequest started MessageType=AudioOnlyRequest Event=200 PayloadBytes=640
```

如果 `CaptureActive=true` 但 `CapturedFrames=0`，插件会在 1.5 秒后重启采集流一次。仍无数据时会报告：

```text
AudioCapture is active but produced zero callback frames after one restart
```

此时检查：

1. Windows **Privacy & security > Microphone** 是否允许桌面应用。
2. Windows 默认输入设备是否正确。
3. 设备是否被其他程序独占。
4. 无线/Hands-Free 麦克风是否已连接并有输入电平。

StopTalking 正常应出现：

```text
StopTalking Enter bIsTalking before=true
EndASR Sent Event=400
```

PTT 在 Event 400 发送后会等待服务端 Event 459，收到 459 后才允许下一轮 `StartTalking`。如果超过 `ASRCompletionWatchdogSeconds`（默认 8 秒）仍没有 459，日志会输出 `ASR TURN TIMEOUT` 并启动自动恢复：先退休旧 Session，停止音频和清理当前 Turn，在短暂宽限期后使用同一 WebSocket 创建全新的 Session；旧 Turn 的音频不会重发，也不会伪造 Event 459 或 `OnASRCompleted`。恢复期间新的 `StartTalking` 会被拒绝，恢复成功后用户需要重新说上一句话。

如果 Session Recovery 在 `SessionRecoveryTimeoutSeconds`（默认 4 秒）内没有收到匹配的新 SessionStarted，插件会升级为 WebSocket Recovery；达到 `MaxAutomaticRecoveryAttempts` 后进入 Error 并广播 `OnSessionRecoveryFailed`。旧 Session 的迟到 Event 459、550、559、352 等会先记录 Raw Trace，再以 `Reason=RetiredSession` 或 `Reason=SessionIDMismatch` 忽略。Raw Trace 位于业务过滤之前，因此可以区分“服务器没有发 459”和“服务器发了但插件因旧 Session 被忽略”。

### No-Speech Diagnostic Test

插件会为每个 PTT Turn 输出 `PTT Audio Summary`、`PTT ASR Event Summary`、TX Sequence、发送线程和 Event 400 队列快照。`Peak`、`RMS`、`MeanAbs`、`ActiveRatio` 和 `MaxActiveRunMs` 只用于诊断能量，不是真正的语音 VAD，不会取消 Turn、阻止 Event 400 或触发额外 Recovery。

Test A：连续 10 次正常讲话。每次按住 PTT 1～3 秒，明确说“测试第一句”“测试第二句”等，然后松开。记录 `NormalASR`、`EmptyASR` 和 `ASRTimeout` 次数。

Test B：先正常说一句；下一轮按住 PTT 2～3 秒且完全不讲话，松开后观察 `EMPTY ASR TURN` 或 `ASR TURN TIMEOUT DIAGNOSTICS`；再正常说一句。至少重复 5 次。

Test C：按住 PTT 5 秒且完全不讲话。比较 `RMS`、`ActiveRatio`、Event 450/451/459 计数和 Outcome，用于排除“只因录音时长不足”的假设。

Event 400 附近应看到：

```text
TX Audio Final Turn=... Seq=... ThreadId=... GameThread=true
TX EndASR Turn=... Seq=... PendingAudioPackets=0 DiscardedAfterDrain=0 ThreadId=... GameThread=true
```

正常情况下 `LastAudioTxSeq < Event400TxSeq`，且 `PendingAudioPackets=0`、`DiscardedAfterDrain=0`。如果发生 Timeout，单条 `ASR TURN TIMEOUT DIAGNOSTICS` 会同时包含音频能量、队列、TX Sequence、Event 计数和线程 ID。只有结合这些字段和真实 PIE 数据后才能判断是否属于 No-Speech。

### ASR Timeout Transport Diagnostics

传输诊断把服务端下行分成三个明确层级：

```text
RX WS FRAME
  -> UE IWebSocket 的二进制回调已收到一个 WebSocket fragment（协议 Parse 之前）

RX PROTOCOL FRAME
  -> 完整 WebSocket message 已完成分片组装，且豆包二进制协议 Parse 成功

RX EVENT
  -> 已从协议帧解析出 Event ID，准备进入现有业务 Handler
```

`RX WS FRAME` 包含单调递增的 `FrameSeq`、回调字节数、final-fragment 标记、线程、Session、PTT Turn/State 和最多 12 个协议头字节，不输出 PCM、Token 或完整 TTS 数据。UE 5.6/5.7 的 `OnBinaryMessage` 提供 `IsFinalFragment`，但不提供 `BytesRemaining`，因此日志明确记录 `BytesRemaining=unavailable`。分片消息还会输出 `RX WS FRAGMENT`；仅在 final fragment 到达后输出 `RX WS MESSAGE COMPLETE` 并进入协议 Parse。

协议解析失败不会静默丢弃，而会输出：

```text
RX PROTOCOL PARSE FAILURE FrameSeq=... TotalBytes=... FirstHeaderBytes=... ParseError=...
```

Event 400 成功交给 `IWebSocket::Send` 后，插件记录 `EVENT400 INBOUND SNAPSHOT`。若 ASR watchdog 超时，`ASR TURN TIMEOUT TRANSPORT` 会同时列出 Event400 前后的 frame sequence、Parse 成功/失败数、ASR event 数、最后一个 WebSocket frame 及相对时间。按以下事实判断：

- `NO SERVER FRAMES AFTER ENDASR`：Event400 后 `FramesReceivedAfterEvent400=0`，插件的 IWebSocket callback 没有收到任何服务器下行 fragment；这不单独证明服务端缺陷。
- `PARSER_DROP_RISK`：Event400 后有 Level-0 frame，且至少一个完整 message 协议 Parse 失败，优先检查 `RX PROTOCOL PARSE FAILURE`。
- `SERVER FRAME RECEIVED BUT NO ASR EVENT PARSED`：Event400 后有 frame 且协议 Parse 成功，但没有解析到 450/451/459；检查返回的其他 Event 和协议类型。

正常 Turn 应依次看到 Event400 的 `TX WS ENQUEUE`、后续 `RX WS FRAME`、`RX PROTOCOL FRAME Event=450/451/459` 与 `RX EVENT Event=450/451/459`。451 和 459 的小型 JSON 每个 Turn、每种 Event 最多打印一次 `SANITIZED ASR JSON`，递归移除 token、credential、access key、secret、authorization、cookie、password 等敏感字段；Chat/TTS 大 JSON 不会完整打印。

`TX WS ENQUEUE` 只表示 UE 5.6/5.7 LWS 实现已将数据加入内部 `SendQueue`。它不表示数据已写入 socket，也不表示服务端 ACK。UE public `IWebSocket` 不暴露 write-completion/error callback；底层写错误只能从 Engine 的 `LogWebSockets` 观察。该 public API 同样不暴露 HTTP Upgrade response headers，因此插件无法合法读取 `X-Tt-Logid`，日志会明确显示 `LOGID_CAPTURE_SUPPORTED=NO`。

## 12. NoContent Dual Recovery Strategy

`push_to_talk` 模式使用 Session 范围的 ASR 成功历史选择恢复路径。每个新 Session 收到 Event 150
后，成功历史都从 `false` 开始；只有非空 NormalASR 收到 Event 459 并正常完成 Turn 后才变为
`true`。`pre_query_round` 仅保留为诊断信息，不参与生产决策。

该策略基于 cross-client experimentally verified workaround 数据：

- First-turn NoContent + Event515：0/35 成功。
- Post-normal NoContent + Event515：35/35 成功。
- First-turn NoContent + Session Refresh：10/10 成功，并复用同一 WebSocket。

因此 Event 459 明确返回 `"no_content": true` 时采用双路径：

```text
当前 Session 尚无成功 NormalASR
  -> FinishSession(旧 Session ID)
  -> 等待 Event 152
  -> StartSession(新 Session ID)
  -> 等待 Event 150
  -> 允许下一次 PTT

当前 Session 已有成功 NormalASR
  -> Event 515，Payload={}
  -> 100ms barrier
  -> 继续复用当前 Session
```

Session Refresh 复用 ASR Timeout Recovery 的生命周期基础设施，但使用独立原因
`FirstNoContent`，不会伪装成 ASRTimeout，也不会与 Event515 同时执行。刷新期间按住 PTT 会保留
讲话意图，并在新 Session Event 150 后启动；若在 Event 150 前松开，则取消 deferred start，不会
幽灵启动麦克风或发送 Event200/Event400。

Event515 路径仍使用当前 Session ID、Full-client request 和精确 JSON `{}`。发送成功后维持官方
workaround 的 100ms barrier，音频协议、TTS AutoInterrupt、ASR Timeout Recovery 和 model 均不变。
这是经过跨客户端实验验证的工程 workaround，不表示服务端问题已永久修复。

编译后在 PIE 中手工验证：

1. 首轮静音：新 Session 第一轮按 PTT 但不说话。期望 `Strategy=SessionRefresh`，没有
   `TX NO_CONTENT RESET Event515`；依次看到 FinishSession、152、StartSession(new)、150，之后正常
   说一句并收到 450/451/459。
2. 正常后静音：`Normal -> Silence -> Normal`。静音轮期望 `Strategy=Event515` 和 100ms barrier，
   不进行 Session Refresh，下一轮收到 450/451/459。
3. 连续使用：`Normal -> Silence -> Normal -> Silence -> Normal`。后续 NoContent 均使用 Event515，
   不出现 ASR Timeout。

## 13. TTS 播放

服务端输出配置为：

- PCM signed 16-bit little-endian。
- Mono。
- 24000 Hz（可在 Settings 中调整）。

插件为每个 Session 维护一个 `USoundWaveProcedural` 和 `UAudioComponent`，不会每收到一包就创建新 UObject。

## 14. Runtime Settings

Blueprint 可调用：

- `SetBotName`
- `SetSystemRole`
- `SetSpeakingStyle`
- `SetSpeaker`
- `SetInputMode`
- `SetLocalInputControlMode`
- `SetVoiceActivityParameters`
- `SetVoiceBargeInParameters`

这些值在下一次 `StartSession` 构造 JSON 时生效，不会修改已经活跃的 Session。

### Hands-Free / VoiceActivity 模式

`LocalInputControlMode` 默认是 `PushToTalk`，因此旧项目行为不变。要启用免按键连续对话，请在
`StartSession` 前通过 Project Settings 或 Blueprint 的 `SetLocalInputControlMode` 选择
`VoiceActivity`，并移除/停用该流程中的 PTT 按键调用。服务端 Session JSON 的 `input_mod` 仍严格为
`push_to_talk`；VoiceActivity 只是 UE 客户端本地决定何时发送 Event200 和 Event400。

VoiceActivity 在 Event150 后持续开启麦克风 Capture。Listening 状态只对最终的 PCM16LE、16kHz、
mono、20ms 音频帧做本地 RMS 检测和 PreRoll 缓存，不上传环境音；确认 SpeechStart 后才开始 Turn，
先上传 PreRoll，再上传实时语音；连续尾部静音达到阈值后自动发送 Event400。默认参数为：

- SpeechStart RMS：`0.008`
- SpeechEnd RMS：`0.004`
- SpeechStart Confirm：`120ms`
- SpeechEnd Silence：`700ms`
- PreRoll：`300ms`
- MinSpeechDuration：`300ms`（第一版用于诊断和调参，不激进丢弃短命令）

### VoiceActivity Barge-In

VoiceActivity 默认启用自动 Barge-in（`bEnableVoiceBargeIn=true`）。服务端 TTS 活跃、本地 TTS
仍在播放或还有 buffered PCM 时，麦克风继续 Capture，并改用更严格的 `0.015` RMS、`200ms`
连续确认参数。确认用户插话后，插件按顺序停止本地 TTS、清空 PCM、通过现有 TTS Client Interrupt
发送 Event515，然后立即创建新的 VoiceActivity Turn 并上传 `300ms` PreRoll；TTS Interrupt 不使用
NoContent Event515 专属的 `100ms` barrier。新 Turn 仍使用 `0.004` End RMS 和 `700ms` End Silence。

可在 Project Settings 配置，或调用
`SetVoiceBargeInParameters(Enabled, BargeInStartRmsThreshold, BargeInConfirmMs)`。Threshold 会 Clamp 到
`0.005～0.1`，Confirm 会 Clamp 到 `100～600ms`。设为 Disabled 后，TTS 期间恢复为只采集、不触发
自动 Turn。PushToTalk AutoInterrupt、服务端 `input_mod=push_to_talk`、NoContent 双路径和 ASR watchdog
不受这些参数影响。

第一版没有 AEC。耳机环境建议先使用默认 `0.015/200ms`；外放导致豆包声音误触时，依次把 Threshold
提高到 `0.02` 或 `0.025`，并把 Confirm 提高到 `250ms` 或 `300ms`。PreRoll 可能同时包含扬声器回声
和用户句首，这是为了优先保证用户首字不丢失。

建议 PIE 手测：先静音 10 秒并确认没有 Event200/Event400；然后不按键直接说“你好，能听到我吗？”，
确认依次出现 `VAD SPEECH START`、Event200、`VAD SPEECH END`、Event400、450/451/459、Chat 和 TTS；
在豆包 TTS 播放中直接说“等一下”，确认依次出现 `VAD BARGE-IN CONFIRMED`、
`TTS CLIENT INTERRUPT Event=515`、`VOICE ACTIVITY BARGE-IN TURN START` 和 Event200；继续讲话后停顿
700ms，应收到 Event400、450/451/459 和新 TTS。建议以 Normal→TTS→Barge-in 的方式连续测试至少五轮。

### 暂停 / 继续当前会话

Blueprint 可直接调用 `PauseSession`、`ResumeSession`、`ToggleSessionPause`，并通过
`IsSessionPaused` 查询状态或绑定 `OnSessionPauseChanged` 更新按钮。Pause 是 UE 本地输入控制，
**不等于 FinishSession**：它不会关闭 WebSocket、不会结束豆包 Session、不会发送暂停协议，也不会
改变 SessionID；Resume 同样不需要重新 Connect 或 StartSession。

VoiceActivity Listening 暂停后麦克风仍持续 Capture，但 Upload 保持关闭，VAD、PTT 和 Barge-in 都不能
创建新 Turn。Pause 和 Resume 都会清空 VAD Candidate 与 `300ms` PreRoll，所以暂停期间录到的声音不会
在恢复后上传。若 Pause 时用户正在讲话，插件会停止接收新 PCM，drain 已排队的真实音频，并复用现有
Event400 收尾后等待 459；如果已经 Awaiting 459，则不会重复发送 Event400。

Pause 不会打断正在生成或播放的 Chat/TTS，也不会发送 TTS Client Interrupt Event515。自动
NoContent/ASR Timeout Session Recovery 或 WebSocket Recovery 建立新 Session 后，本地 Pause 状态仍会
保留；用户真正 FinishSession、Disconnect，或之后主动 StartSession 时，Pause 状态恢复为 false。

推荐 UI：按钮 `OnClicked → ToggleSessionPause`，并根据 `OnSessionPauseChanged(bool)` 切换“暂停会话”与
“继续会话”。手测时记录 Pause 前的 SessionID，暂停讲话 10 秒后 Resume，确认 SessionID 不变且没有
Event200/Event400/Event515；Resume 后重新讲话应正常生成新 Turn。

### 远端 Connection Expired 自动恢复

WebSocket 的非 clean 异常关闭（包括现有 `1006`）继续使用原有自动重连定时器。除此之外，当远端返回
`Code=1000`、客户端没有请求关闭，并且 Reason 以不区分大小写的方式包含
`connection expired` 时，也会进入同一个 `ScheduleReconnect` 流程。它会重新建立 WebSocket、发送
StartConnection，并在 ConnectionStarted 后恢复一个新 Session；新 SessionID 可以与过期前不同。

并非所有 `1000` 都会重连。用户主动 `Disconnect`、PIE End、Subsystem Deinitialize，以及其他正常
clean close 都不会自动连接回来。`ReconnectHandle` 会阻止 ConnectionError 和 OnClosed 为同一次故障
建立重复 timer，重连次数与延迟仍使用原有配置。

如果过期前 Local Session 已暂停，重连恢复的新 Session 仍保持暂停；未暂停则正常恢复 VoiceActivity。
该能力没有增加 keep-alive、heartbeat 或 WebSocket ping，也没有修改 VoiceActivity、Barge-in、PTT、
Event515、NoContent 或 ASR Timeout Recovery。

## 15. 正常关闭

推荐顺序：

```text
StopTalking（如果正在录音）
  → FinishSession
  → 等待 OnSessionFinished
  → Disconnect
```

GameInstance 销毁时 Subsystem 也会解绑 WebSocket Delegate，停止并关闭 AudioCapture，清理 ticker、TTS 和缓冲区。

## 16. 迁移插件

1. 复制 `Plugins/DoubaoRealtime` 到新 UE 5.6 或 UE 5.7 C++ 项目。
2. 不需要复制本项目 Content 或 Source。
3. Generate Project Files 并编译。
4. 启用 `DoubaoRealtime` 和 `AudioCapture`。
5. 在 Project Settings 填写凭证。
6. Blueprint 获取 `DoubaoRealtimeSubsystem` 后按本文流程调用。

## 17. 密钥安全

- 插件日志不输出 AccessKey。
- 不要把真实凭证写入 C++ 默认值。
- 提交前检查 `Config/DefaultGame.ini` 和 `git diff --cached`。
- 如果凭证曾被提交到公开仓库，应立即在火山引擎控制台轮换，仅删除 Git 文件不能使历史中的密钥失效。
