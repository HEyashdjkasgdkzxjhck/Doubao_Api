# DouBao_Api

Unreal Engine 5.7 C++ 豆包 Realtime Voice 示例项目。核心功能由完全自包含的 `Plugins/DoubaoRealtime` Runtime 插件提供，Blueprint 只负责配置、调用和 UI 业务接入。

## 功能

- 火山引擎/豆包 Realtime Dialogue WebSocket 连接。
- StartConnection / StartSession / FinishSession 状态机。
- Push-To-Talk 麦克风采集、Mono 混音、16 kHz 重采样和 PCM16LE 分包。
- ASR、Chat、TTS、Usage 和 Error 结构化 Blueprint 事件。
- PCM16LE TTS 流式播放，无需 SoundWave 资产。
- 文本问答、RAG 文本、SayHello 和 ClientInterrupt。
- 有上限的 WebSocket 意外断线重连。

## 快速开始

1. 使用 Unreal Engine 5.7 打开 `DouBao_Api.uproject`。
2. 在 **Project Settings > Plugins > Doubao Realtime** 中填写火山引擎凭证。
3. Blueprint 中调用 **Get Doubao Realtime Subsystem**。
4. `Connect` 成功后，在 `OnConnectionStarted` 中调用 `StartSession`。
5. `OnSessionStarted` 后即可发送文本或开始 Push-To-Talk。

完整安装、Blueprint 接线、音频链、事件与排错请阅读：

[详细使用教程](Docs/DoubaoRealtime使用教程.md)

## 安全提醒

仓库中的 `AppID` 和 `AccessKey` 保持为空。不要把真实 AccessKey、Token 或带凭证的日志提交到 Git。
