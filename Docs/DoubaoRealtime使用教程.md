# DoubaoRealtime 详细使用教程

## 1. 概述

`DoubaoRealtime` 是 Unreal Engine 5.7 Runtime C++ 插件，通过 UE 原生 `WebSockets`、`AudioCapture`和 `USoundWaveProcedural` 实现豆包实时语音对话。

插件不依赖：

- 项目自定义 C++ 模块。
- `/Game/` 下的 Blueprint、Widget、SoundWave 或输入资产。
- VaRest、FFmpeg、Opus 或第三方 WebSocket 库。

因此可以单独复制 `Plugins/DoubaoRealtime` 到其他 UE 5.7 C++ 项目。

## 2. 环境要求

- Windows 10/11。
- Unreal Engine 5.7。
- Visual Studio 2022，安装 **Desktop development with C++** 和 **Game development with C++** workload。
- Windows 设置中允许桌面应用访问麦克风。
- 可用的火山引擎豆包 Realtime Dialogue 应用与凭证。

## 3. 获取和编译项目

```powershell
git clone https://github.com/HEyashdjkasgdkzxjhck/Doubao_Api.git
cd Doubao_Api
```

右键 `DouBao_Api.uproject` 选择 **Generate Visual Studio project files**，然后编译：

```powershell
& "E:\Program Files\Epic Games\UE_5.7\Engine\Build\BatchFiles\Build.bat" `
  DouBao_ApiEditor Win64 Development `
  -Project="$PWD\DouBao_Api.uproject" `
  -WaitMutex -NoHotReload
```

如果 UE 安装在其他目录，请替换 `Build.bat` 路径。编译时若提示 Live Coding 正在运行，请关闭编辑器后重试。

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
| OnASRStarted / Text / Ended | 语音识别状态和文本 |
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

## 12. TTS 播放

服务端输出配置为：

- PCM signed 16-bit little-endian。
- Mono。
- 24000 Hz（可在 Settings 中调整）。

插件为每个 Session 维护一个 `USoundWaveProcedural` 和 `UAudioComponent`，不会每收到一包就创建新 UObject。

## 13. Runtime Settings

Blueprint 可调用：

- `SetBotName`
- `SetSystemRole`
- `SetSpeakingStyle`
- `SetSpeaker`
- `SetInputMode`

这些值在下一次 `StartSession` 构造 JSON 时生效，不会修改已经活跃的 Session。

## 14. 正常关闭

推荐顺序：

```text
StopTalking（如果正在录音）
  → FinishSession
  → 等待 OnSessionFinished
  → Disconnect
```

GameInstance 销毁时 Subsystem 也会解绑 WebSocket Delegate，停止并关闭 AudioCapture，清理 ticker、TTS 和缓冲区。

## 15. 迁移插件

1. 复制 `Plugins/DoubaoRealtime` 到新 UE 5.7 C++ 项目。
2. 不需要复制本项目 Content 或 Source。
3. Generate Project Files 并编译。
4. 启用 `DoubaoRealtime` 和 `AudioCapture`。
5. 在 Project Settings 填写凭证。
6. Blueprint 获取 `DoubaoRealtimeSubsystem` 后按本文流程调用。

## 16. 密钥安全

- 插件日志不输出 AccessKey。
- 不要把真实凭证写入 C++ 默认值。
- 提交前检查 `Config/DefaultGame.ini` 和 `git diff --cached`。
- 如果凭证曾被提交到公开仓库，应立即在火山引擎控制台轮换，仅删除 Git 文件不能使历史中的密钥失效。
