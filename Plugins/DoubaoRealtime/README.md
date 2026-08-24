# Doubao Realtime for Unreal Engine 5.6 / 5.7

`DoubaoRealtime` is a content-free Runtime C++ plugin for Volcengine/Doubao realtime dialogue. It uses Unreal Engine's WebSockets, AudioCapture, and procedural audio APIs; no project module, Blueprint asset, SoundWave asset, or third-party library is required.

## Installation and configuration

1. Copy the complete `DoubaoRealtime` directory into a UE 5.6 or UE 5.7 C++ project's `Plugins` directory. The final path must be `YourProject/Plugins/DoubaoRealtime/DoubaoRealtime.uplugin`.
2. Generate project files, build, and enable **Doubao Realtime** and **Audio Capture**.
3. In **Project Settings > Plugins > Doubao Realtime**, enter Endpoint, App ID, Access Key, Resource ID, and App Key. The Access Key is never written to plugin logs.
4. Obtain the subsystem with the Blueprint node **Get Doubao Realtime Subsystem**.

For the complete Chinese installation, Blueprint, Push-To-Talk, VoiceActivity, Barge-in, pause/resume, diagnostics, and recovery guide, see [DoubaoRealtime 详细使用教程](../../Docs/DoubaoRealtime使用教程.md).

## Blueprint flow

Typical startup:

1. Call `Connect`.
2. Handle `OnConnectionStarted`, then call `StartSession`.
3. Handle `OnSessionStarted` before sending text or microphone audio.
4. Use `SendTextQuery`, `SayHello`, or `SendRAGText` for non-microphone input.
5. For push-to-talk, call `StartTalking` on button press and `StopTalking` on release.
6. Call `FinishSession`, then `Disconnect` during normal shutdown.

`SetBotName`, `SetSystemRole`, `SetSpeakingStyle`, `SetSpeaker`, and `SetInputMode` update the next `StartSession` payload. They do not mutate a session already in progress.

## Audio formats

- Capture accepts the default device's actual Float32 sample rate/channel count, downmixes to mono, linearly resamples to 16 kHz, converts to signed PCM16 little-endian, and sends 320-sample/640-byte packets.
- TTS requests mono PCM16 little-endian and maintains one runtime `USoundWaveProcedural` stream at the configured output sample rate (24 kHz by default).
- `InterruptResponse` immediately stops and clears local TTS audio before sending ClientInterrupt.

## Recovery and lifecycle

Unexpected WebSocket failures use a single delayed reconnect task bounded by `MaxReconnectAttempts` and `ReconnectDelay`. Manual `Disconnect`, subsystem deinitialization, session finish, and object destruction remove ticker/WebSocket delegates and stop/close capture and playback resources.

## Validation boundary

The plugin includes automation tests for the reference StartConnection frame, big-endian fields, session IDs/server-frame parsing, StartSession framing, and 48 kHz stereo-to-16 kHz mono resampling. A real service handshake, Event 50/150 response, microphone device, and audible TTS still require valid credentials and runtime testing in the destination environment.
