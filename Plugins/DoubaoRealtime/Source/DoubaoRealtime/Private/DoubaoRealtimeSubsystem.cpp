#include "DoubaoRealtimeSubsystem.h"

#include "DoubaoRealtimeLog.h"
#include "DoubaoRealtimeSettings.h"
#include "Audio/DoubaoAudioResampler.h"
#include "Audio/DoubaoMicrophoneCapture.h"
#include "Audio/DoubaoStreamingAudioPlayer.h"
#include "Chat/DoubaoChatResponseAggregator.h"
#include "Network/DoubaoWebSocketClient.h"
#include "Protocol/DoubaoBinaryProtocol.h"
#include "Protocol/DoubaoSessionPayload.h"
#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
    const TCHAR* InputModeToString(EDoubaoInputMode InputMode)
    {
        return InputMode == EDoubaoInputMode::PushToTalk ? TEXT("push_to_talk") : TEXT("server_vad");
    }

    FString SerializeJson(const TSharedRef<FJsonObject>& Object)
    {
        FString Result;
        const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Result);
        FJsonSerializer::Serialize(Object, Writer);
        return Result;
    }

    TSharedPtr<FJsonObject> ParseJsonObject(const FString& Json)
    {
        TSharedPtr<FJsonObject> Object;
        const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
        FJsonSerializer::Deserialize(Reader, Object);
        return Object;
    }

    TSharedPtr<FJsonObject> FindPayloadObject(const TSharedPtr<FJsonObject>& Root)
    {
        if (!Root.IsValid())
        {
            return nullptr;
        }

        static const TCHAR* CandidateNames[] = {TEXT("data"), TEXT("result"), TEXT("payload")};
        for (const TCHAR* Name : CandidateNames)
        {
            const TSharedPtr<FJsonObject>* Child = nullptr;
            if (Root->TryGetObjectField(Name, Child) && Child && Child->IsValid())
            {
                return *Child;
            }
        }
        return Root;
    }

    FString GetString(const TSharedPtr<FJsonObject>& Object, const TCHAR* Name)
    {
        FString Result;
        if (Object.IsValid())
        {
            Object->TryGetStringField(Name, Result);
        }
        return Result;
    }

    int64 GetInteger(const TSharedPtr<FJsonObject>& Object, const TCHAR* Name)
    {
        double Result = 0.0;
        if (Object.IsValid())
        {
            Object->TryGetNumberField(Name, Result);
        }
        return static_cast<int64>(Result);
    }

    FDoubaoSessionInfo MakeSessionInfo(const FString& ConnectionID, const FString& SessionID, const FString& DialogID)
    {
        FDoubaoSessionInfo Info;
        Info.ConnectionID = ConnectionID;
        Info.SessionID = SessionID;
        Info.DialogID = DialogID;
        return Info;
    }
}

UDoubaoRealtimeSubsystem::UDoubaoRealtimeSubsystem() = default;
UDoubaoRealtimeSubsystem::~UDoubaoRealtimeSubsystem() = default;

void UDoubaoRealtimeSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);

    const UDoubaoRealtimeSettings* Settings = GetDefault<UDoubaoRealtimeSettings>();
    RuntimeBotName = Settings->BotName;
    RuntimeSystemRole = Settings->SystemRole;
    RuntimeSpeakingStyle = Settings->SpeakingStyle;
    RuntimeSpeaker = Settings->Speaker;
    RuntimeInputMode = Settings->InputMode;
    AudioResampler = MakeShared<FDoubaoAudioResampler>();
    MicrophoneCapture = MakeShared<FDoubaoMicrophoneCapture>();
    StreamingAudioPlayer = MakeShared<FDoubaoStreamingAudioPlayer>();
    ResponsePlaybackState = MakeShared<FDoubaoResponsePlaybackState>();
    ChatResponseAggregator = MakeShared<FDoubaoChatResponseAggregator>();
    ResponsePlaybackPumpHandle = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateUObject(this, &UDoubaoRealtimeSubsystem::PumpResponsePlayback), 0.05f);

    UE_LOG(LogDoubaoRealtime, Log, TEXT("Doubao Realtime subsystem initialized"));
}

void UDoubaoRealtimeSubsystem::Deinitialize()
{
    if (ResponsePlaybackPumpHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(ResponsePlaybackPumpHandle);
        ResponsePlaybackPumpHandle.Reset();
    }
    ShutdownSessionAudio();
    Disconnect();
    StreamingAudioPlayer.Reset();
    AudioResampler.Reset();
    MicrophoneCapture.Reset();
    ResponsePlaybackState.Reset();
    ChatResponseAggregator.Reset();
    WebSocketClient.Reset();
    UE_LOG(LogDoubaoRealtime, Log, TEXT("Doubao Realtime subsystem deinitialized"));
    Super::Deinitialize();
}

void UDoubaoRealtimeSubsystem::Connect()
{
    CancelReconnect();
    ReconnectAttempts = 0;
    ConnectInternal();
}

void UDoubaoRealtimeSubsystem::ConnectInternal()
{
    if (State != EDoubaoRealtimeState::Disconnected && State != EDoubaoRealtimeState::Error)
    {
        ReportError(0, 0, TEXT("Connect is only valid while disconnected"), false);
        return;
    }

    const UDoubaoRealtimeSettings* Settings = GetDefault<UDoubaoRealtimeSettings>();
    FDoubaoWebSocketConfig Config;
    Config.Endpoint = Settings->Endpoint;
    Config.AppID = Settings->AppID;
    Config.AccessKey = Settings->AccessKey;
    Config.ResourceID = Settings->ResourceID;
    Config.AppKey = Settings->AppKey;
    ConnectionID = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
    Config.ConnectionID = ConnectionID;

    if (WebSocketClient.IsValid())
    {
        WebSocketClient->Shutdown();
    }
    WebSocketClient = MakeShared<FDoubaoWebSocketClient>();

    TWeakObjectPtr<UDoubaoRealtimeSubsystem> WeakThis(this);
    WebSocketClient->SetCallbacks(
        [WeakThis]()
        {
            AsyncTask(ENamedThreads::GameThread, [WeakThis]()
            {
                if (WeakThis.IsValid())
                {
                    WeakThis->HandleWebSocketConnected();
                }
            });
        },
        [WeakThis](const FString& Error)
        {
            AsyncTask(ENamedThreads::GameThread, [WeakThis, Error]()
            {
                if (WeakThis.IsValid())
                {
                    WeakThis->HandleWebSocketError(Error);
                }
            });
        },
        [WeakThis](int32 StatusCode, const FString& Reason, bool bWasClean)
        {
            AsyncTask(ENamedThreads::GameThread, [WeakThis, StatusCode, Reason, bWasClean]()
            {
                if (WeakThis.IsValid())
                {
                    WeakThis->HandleWebSocketClosed(StatusCode, Reason, bWasClean);
                }
            });
        },
        [WeakThis](TArray<uint8>&& Message)
        {
            AsyncTask(ENamedThreads::GameThread, [WeakThis, Message = MoveTemp(Message)]() mutable
            {
                if (WeakThis.IsValid())
                {
                    WeakThis->HandleBinaryMessage(MoveTemp(Message));
                }
            });
        });

    FString Error;
    bDisconnectRequested = false;
    SetState(EDoubaoRealtimeState::WebSocketConnecting);
    if (!WebSocketClient->Connect(Config, Error))
    {
        ReportError(0, 0, Error);
        ScheduleReconnect();
    }
}

void UDoubaoRealtimeSubsystem::Disconnect()
{
    bDisconnectRequested = true;
    CancelReconnect();
    ReconnectAttempts = 0;
    ShutdownSessionAudio();
    if (WebSocketClient.IsValid() && WebSocketClient->IsConnected() &&
        State != EDoubaoRealtimeState::WebSocketConnecting && State != EDoubaoRealtimeState::WebSocketConnected)
    {
        SendJsonEvent(DoubaoEvent::FinishConnection, TEXT("{}"));
        UE_LOG(LogDoubaoRealtime, Log, TEXT("FinishConnection Sent"));
    }
    if (WebSocketClient.IsValid())
    {
        WebSocketClient->Disconnect();
    }
    SetState(EDoubaoRealtimeState::Disconnected);
}
void UDoubaoRealtimeSubsystem::StartSession()
{
    if (State != EDoubaoRealtimeState::ConnectionStarted)
    {
        ReportError(DoubaoEvent::StartSession, 0, TEXT("StartSession requires ConnectionStarted"), false);
        return;
    }

    const UDoubaoRealtimeSettings* Settings = GetDefault<UDoubaoRealtimeSettings>();
    SessionID = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
    DialogID.Reset();

    FDoubaoSessionPayloadConfig PayloadConfig;
    PayloadConfig.BotName = RuntimeBotName;
    PayloadConfig.SystemRole = RuntimeSystemRole;
    PayloadConfig.SpeakingStyle = RuntimeSpeakingStyle;
    PayloadConfig.InputMode = InputModeToString(RuntimeInputMode);
    PayloadConfig.Model = Settings->Model;
    PayloadConfig.Speaker = RuntimeSpeaker;
    PayloadConfig.OutputSampleRate = Settings->OutputSampleRate;
    PayloadConfig.SpeechRate = Settings->SpeechRate;
    PayloadConfig.LoudnessRate = Settings->LoudnessRate;
    PayloadConfig.bEnableLoudnessNormalization = Settings->bEnableLoudnessNormalization;
    PayloadConfig.bEnableConversationTruncate = Settings->bEnableConversationTruncate;
    PayloadConfig.bEnableWebSearch = Settings->bEnableWebSearch;

    UE_LOG(LogDoubaoRealtime, Log, TEXT("StartSession Runtime Config InputMode=%s SessionID=%s"),
        InputModeToString(RuntimeInputMode), *SessionID);
    SetState(EDoubaoRealtimeState::SessionStarting);
    if (SendJsonEvent(DoubaoEvent::StartSession, FDoubaoSessionPayload::Build(PayloadConfig), SessionID))
    {
        UE_LOG(LogDoubaoRealtime, Log, TEXT("StartSession Sent SessionID=%s"), *SessionID);
    }
}

void UDoubaoRealtimeSubsystem::FinishSession()
{
    if (State != EDoubaoRealtimeState::SessionActive)
    {
        ReportError(DoubaoEvent::FinishSession, 0, TEXT("FinishSession requires an active session"), false);
        return;
    }

    StopAudioInput(true);
    ClearPendingChatResponses();
    SetState(EDoubaoRealtimeState::SessionFinishing);
    if (SendJsonEvent(DoubaoEvent::FinishSession, TEXT("{}"), SessionID))
    {
        UE_LOG(LogDoubaoRealtime, Log, TEXT("FinishSession Sent SessionID=%s"), *SessionID);
    }
}
void UDoubaoRealtimeSubsystem::StartTalking()
{
    RefreshResponsePlaybackState();
    const bool bShouldInterrupt = ShouldInterruptCurrentResponse();
    const bool bMicrophoneValid = MicrophoneCapture.IsValid();
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("StartTalking Enter State=%s SessionID=%s InputMode=%s bIsTalking=%s ServerTTSActive=%s LocalAudioPlaying=%s BufferedPCMBytes=%d ShouldInterrupt=%s MicrophoneValid=%s StreamOpen=%s CaptureActive=%s AudioUploadEnabled=%s"),
        *UEnum::GetValueAsString(State),
        SessionID.IsEmpty() ? TEXT("<none>") : *SessionID,
        InputModeToString(RuntimeInputMode),
        bIsTalking ? TEXT("true") : TEXT("false"),
        ResponsePlaybackState.IsValid() && ResponsePlaybackState->bServerTTSActive ? TEXT("true") : TEXT("false"),
        ResponsePlaybackState.IsValid() && ResponsePlaybackState->bLocalAudioPlaying ? TEXT("true") : TEXT("false"),
        ResponsePlaybackState.IsValid() ? ResponsePlaybackState->BufferedPCMBytes : 0,
        bShouldInterrupt ? TEXT("true") : TEXT("false"),
        bMicrophoneValid ? TEXT("true") : TEXT("false"),
        bMicrophoneValid && MicrophoneCapture->IsStreamOpen() ? TEXT("true") : TEXT("false"),
        bMicrophoneValid && MicrophoneCapture->IsCapturing() ? TEXT("true") : TEXT("false"),
        bMicrophoneValid && MicrophoneCapture->IsAudioUploadEnabled() ? TEXT("true") : TEXT("false"));

    if (!IsSessionActive())
    {
        ReportError(DoubaoEvent::TaskRequest, 0, TEXT("StartTalking requires an active session"), false);
        return;
    }
    if (bIsTalking)
    {
        UE_LOG(LogDoubaoRealtime, Warning, TEXT("StartTalking ignored because talking is already active"));
        return;
    }
    if (bShouldInterrupt)
    {
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("StartTalking AutoInterrupt ReplyID=%s ServerTTSActive=%s LocalAudioPlaying=%s BufferedPCMBytes=%d"),
            ResponsePlaybackState.IsValid() && !ResponsePlaybackState->CurrentReplyID.IsEmpty()
                ? *ResponsePlaybackState->CurrentReplyID
                : TEXT("<none>"),
            ResponsePlaybackState.IsValid() && ResponsePlaybackState->bServerTTSActive ? TEXT("true") : TEXT("false"),
            ResponsePlaybackState.IsValid() && ResponsePlaybackState->bLocalAudioPlaying ? TEXT("true") : TEXT("false"),
            ResponsePlaybackState.IsValid() ? ResponsePlaybackState->BufferedPCMBytes : 0);
        InterruptCurrentResponseInternal(true);
        if (!IsSessionActive())
        {
            return;
        }
    }
    if (!MicrophoneCapture.IsValid() || !AudioResampler.IsValid())
    {
        ReportError(DoubaoEvent::TaskRequest, 0, TEXT("Microphone capture is unavailable"), false);
        return;
    }

    FString Error;
    if (!MicrophoneCapture->Start(*AudioResampler, Error))
    {
        ReportError(DoubaoEvent::TaskRequest, 0, Error, false);
        return;
    }

    const bool bPreviousTalking = bIsTalking;
    bIsTalking = true;
    bAudioTaskRequestStarted = false;
    bAudioSendFailureLogged = false;
    bCaptureRestartAttempted = false;
    bCaptureStallReported = false;
    AudioPacketsSent = 0;
    PreviousCapturedFrames = 0;
    PreviousCapturedSamples = 0;
    PreviousPcmBytesGenerated = 0;
    PreviousPacketsQueued = 0;
    PreviousPacketsDequeued = 0;
    PreviousPacketsSent = 0;
    LastAudioStatisticsTime = FPlatformTime::Seconds();
    AudioCaptureStartTime = LastAudioStatisticsTime;

    if (!MicrophonePumpHandle.IsValid())
    {
        MicrophonePumpHandle = FTSTicker::GetCoreTicker().AddTicker(
            FTickerDelegate::CreateUObject(this, &UDoubaoRealtimeSubsystem::PumpMicrophonePackets), 0.01f);
    }
    UE_LOG(LogDoubaoRealtime, Log, TEXT("Talking=%s -> true AudioUploadEnabled=%s"),
        bPreviousTalking ? TEXT("true") : TEXT("false"),
        MicrophoneCapture->IsAudioUploadEnabled() ? TEXT("true") : TEXT("false"));
    UE_LOG(LogDoubaoRealtime, Log, TEXT("Microphone Started"));
}

void UDoubaoRealtimeSubsystem::StopTalking()
{
    const bool bMicrophoneValid = MicrophoneCapture.IsValid();
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("StopTalking Enter bIsTalking before=%s SessionActive=%s InputMode=%s CaptureActive=%s AudioUploadEnabled=%s"),
        bIsTalking ? TEXT("true") : TEXT("false"),
        IsSessionActive() ? TEXT("true") : TEXT("false"),
        InputModeToString(RuntimeInputMode),
        bMicrophoneValid && MicrophoneCapture->IsCapturing() ? TEXT("true") : TEXT("false"),
        bMicrophoneValid && MicrophoneCapture->IsAudioUploadEnabled() ? TEXT("true") : TEXT("false"));
    StopAudioInput(true);
}
void UDoubaoRealtimeSubsystem::SendTextQuery(const FString& Text)
{
    if (!IsSessionActive() || Text.TrimStartAndEnd().IsEmpty())
    {
        ReportError(DoubaoEvent::ChatTextQuery, 0, TEXT("SendTextQuery requires an active session and non-empty text"), false);
        return;
    }
    const TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
    Payload->SetStringField(TEXT("content"), Text);
    SendJsonEvent(DoubaoEvent::ChatTextQuery, SerializeJson(Payload), SessionID);
}

void UDoubaoRealtimeSubsystem::SendRAGText(const FString& ExternalRAG)
{
    if (!IsSessionActive() || ExternalRAG.TrimStartAndEnd().IsEmpty())
    {
        ReportError(DoubaoEvent::ChatRAGText, 0, TEXT("SendRAGText requires an active session and non-empty content"), false);
        return;
    }
    const TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
    Payload->SetStringField(TEXT("content"), ExternalRAG);
    SendJsonEvent(DoubaoEvent::ChatRAGText, SerializeJson(Payload), SessionID);
}

void UDoubaoRealtimeSubsystem::SayHello()
{
    if (!IsSessionActive())
    {
        ReportError(DoubaoEvent::SayHello, 0, TEXT("SayHello requires an active session"), false);
        return;
    }
    SendJsonEvent(DoubaoEvent::SayHello, TEXT("{}"), SessionID);
}
void UDoubaoRealtimeSubsystem::InterruptResponse()
{
    InterruptCurrentResponseInternal(true);
}

bool UDoubaoRealtimeSubsystem::IsConnected() const
{
    return State == EDoubaoRealtimeState::ConnectionStarted ||
        State == EDoubaoRealtimeState::SessionStarting ||
        State == EDoubaoRealtimeState::SessionActive ||
        State == EDoubaoRealtimeState::SessionFinishing;
}

bool UDoubaoRealtimeSubsystem::IsSessionActive() const { return State == EDoubaoRealtimeState::SessionActive; }
EDoubaoRealtimeState UDoubaoRealtimeSubsystem::GetConnectionState() const { return State; }
FString UDoubaoRealtimeSubsystem::GetDialogID() const { return DialogID; }
FString UDoubaoRealtimeSubsystem::GetSessionID() const { return SessionID; }
bool UDoubaoRealtimeSubsystem::IsResponsePlaying() const
{
    const bool bServerActive = ResponsePlaybackState.IsValid() && ResponsePlaybackState->bServerTTSActive;
    const bool bLocalPlaying = StreamingAudioPlayer.IsValid() && StreamingAudioPlayer->IsLocalAudioPlaying();
    const int32 BufferedBytes = StreamingAudioPlayer.IsValid() ? StreamingAudioPlayer->GetBufferedPCMBytes() : 0;
    return bServerActive || bLocalPlaying || BufferedBytes > 0;
}

bool UDoubaoRealtimeSubsystem::ShouldInterruptCurrentResponse() const
{
    return ResponsePlaybackState.IsValid() && ResponsePlaybackState->ShouldInterrupt();
}

void UDoubaoRealtimeSubsystem::RefreshResponsePlaybackState()
{
    if (!ResponsePlaybackState.IsValid())
    {
        return;
    }

    if (!StreamingAudioPlayer.IsValid())
    {
        ResponsePlaybackState->UpdateLocalPlayback(false, 0);
        return;
    }

    const bool bPlaybackFinished =
        StreamingAudioPlayer->RefreshPlaybackState(ResponsePlaybackState->bServerTTSActive);
    ResponsePlaybackState->UpdateLocalPlayback(
        StreamingAudioPlayer->IsLocalAudioPlaying(),
        StreamingAudioPlayer->GetBufferedPCMBytes());

    if (bPlaybackFinished)
    {
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("Local TTS playback finished ReplyID=%s BufferedPCMBytes=%d"),
            ResponsePlaybackState->CurrentReplyID.IsEmpty()
                ? TEXT("<none>")
                : *ResponsePlaybackState->CurrentReplyID,
            ResponsePlaybackState->BufferedPCMBytes);
    }
}

bool UDoubaoRealtimeSubsystem::PumpResponsePlayback(float DeltaTime)
{
    RefreshResponsePlaybackState();
    return true;
}

void UDoubaoRealtimeSubsystem::InterruptCurrentResponseInternal(bool bSendClientInterrupt)
{
    if (bSendClientInterrupt && !IsSessionActive())
    {
        ReportError(DoubaoEvent::ClientInterrupt, 0, TEXT("InterruptResponse requires an active session"), false);
        return;
    }

    RefreshResponsePlaybackState();
    const FString InterruptedReplyID =
        ResponsePlaybackState.IsValid() ? ResponsePlaybackState->CurrentReplyID : FString();
    const FString InterruptedQuestionID =
        ResponsePlaybackState.IsValid() ? ResponsePlaybackState->CurrentQuestionID : FString();

    if (ChatResponseAggregator)
    {
        ChatResponseAggregator->Interrupt(InterruptedQuestionID, InterruptedReplyID);
    }

    if (StreamingAudioPlayer.IsValid())
    {
        StreamingAudioPlayer->StopAndClear();
    }
    UE_LOG(LogDoubaoRealtime, Log, TEXT("Local TTS playback stopped"));

    if (ResponsePlaybackState.IsValid())
    {
        ResponsePlaybackState->ResetAfterInterrupt();
    }
    bStaleAudioDropLogged = false;
    UE_LOG(LogDoubaoRealtime, Log, TEXT("Buffered PCM cleared"));

    if (bSendClientInterrupt && SendJsonEvent(DoubaoEvent::ClientInterrupt, TEXT("{}"), SessionID))
    {
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("ClientInterrupt Event=515 Sent ReplyID=%s SessionID=%s"),
            InterruptedReplyID.IsEmpty() ? TEXT("<none>") : *InterruptedReplyID,
            *SessionID);
        OnInterrupted.Broadcast();
    }
}
void UDoubaoRealtimeSubsystem::SetBotName(const FString& Value) { RuntimeBotName = Value; }
void UDoubaoRealtimeSubsystem::SetSystemRole(const FString& Value) { RuntimeSystemRole = Value; }
void UDoubaoRealtimeSubsystem::SetSpeakingStyle(const FString& Value) { RuntimeSpeakingStyle = Value; }
void UDoubaoRealtimeSubsystem::SetSpeaker(const FString& Value) { RuntimeSpeaker = Value; }
void UDoubaoRealtimeSubsystem::SetInputMode(EDoubaoInputMode Value) { RuntimeInputMode = Value; }

void UDoubaoRealtimeSubsystem::HandleWebSocketConnected()
{
    CancelReconnect();
    SetState(EDoubaoRealtimeState::WebSocketConnected);
    OnWebSocketConnected.Broadcast();
    SetState(EDoubaoRealtimeState::ConnectionStarting);
    if (SendJsonEvent(DoubaoEvent::StartConnection, TEXT("{}")))
    {
        UE_LOG(LogDoubaoRealtime, Log, TEXT("StartConnection Sent"));
    }
    else
    {
        ScheduleReconnect();
    }
}

void UDoubaoRealtimeSubsystem::HandleWebSocketError(const FString& Message)
{
    ClearPendingChatResponses();
    ReportError(0, 0, Message);
    ScheduleReconnect();
}

void UDoubaoRealtimeSubsystem::HandleWebSocketClosed(int32 StatusCode, const FString& Reason, bool bWasClean)
{
    const bool bExpected = bDisconnectRequested || bWasClean;
    ClearPendingChatResponses();
    SetState(EDoubaoRealtimeState::Disconnected);
    if (!bExpected)
    {
        ReportError(0, StatusCode, FString::Printf(TEXT("WebSocket closed unexpectedly: %s"), *Reason), false);
        ScheduleReconnect();
    }
}

void UDoubaoRealtimeSubsystem::ScheduleReconnect()
{
    if (bDisconnectRequested || ReconnectHandle.IsValid())
    {
        return;
    }

    const UDoubaoRealtimeSettings* Settings = GetDefault<UDoubaoRealtimeSettings>();
    if (ReconnectAttempts >= Settings->MaxReconnectAttempts)
    {
        UE_LOG(LogDoubaoRealtime, Warning, TEXT("Reconnect limit reached (%d)"), Settings->MaxReconnectAttempts);
        return;
    }

    ++ReconnectAttempts;
    UE_LOG(LogDoubaoRealtime, Warning, TEXT("Scheduling reconnect attempt %d/%d in %.2f seconds"),
        ReconnectAttempts, Settings->MaxReconnectAttempts, Settings->ReconnectDelay);
    ReconnectHandle = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateUObject(this, &UDoubaoRealtimeSubsystem::HandleReconnect), Settings->ReconnectDelay);
}

void UDoubaoRealtimeSubsystem::CancelReconnect()
{
    if (ReconnectHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(ReconnectHandle);
        ReconnectHandle.Reset();
    }
}

bool UDoubaoRealtimeSubsystem::HandleReconnect(float DeltaTime)
{
    ReconnectHandle.Reset();
    if (bDisconnectRequested)
    {
        return false;
    }
    SetState(EDoubaoRealtimeState::Disconnected);
    ConnectInternal();
    return false;
}

void UDoubaoRealtimeSubsystem::HandleBinaryMessage(TArray<uint8>&& Message)
{
    const FDoubaoParsedFrame Frame = FDoubaoBinaryProtocol::Parse(Message);
    if (!Frame.bValid)
    {
        ReportError(Frame.Event, Frame.ErrorCode, FString::Printf(TEXT("Protocol parse failed: %s"), *Frame.ParseError));
        return;
    }

    UE_LOG(LogDoubaoRealtime, Verbose, TEXT("Protocol frame Event=%d Type=%u PayloadBytes=%d"),
        Frame.Event, static_cast<uint8>(Frame.MessageType), Frame.Payload.Num());

    if (Frame.MessageType == EDoubaoMessageType::Error)
    {
        ReportError(Frame.Event, Frame.ErrorCode, Frame.PayloadAsUtf8());
        return;
    }

    switch (Frame.Event)
    {
    case DoubaoEvent::ConnectionStarted:
        ReconnectAttempts = 0;
        SetState(EDoubaoRealtimeState::ConnectionStarted);
        UE_LOG(LogDoubaoRealtime, Log, TEXT("ConnectionStarted"));
        {
            FDoubaoSessionInfo Info;
            Info.ConnectionID = ConnectionID;
            OnConnectionStarted.Broadcast(Info);
        }
        break;
    case DoubaoEvent::ConnectionFailed:
        ReportError(Frame.Event, 0, Frame.PayloadAsUtf8());
        OnConnectionFailed.Broadcast(FDoubaoErrorInfo{Frame.Event, 0, Frame.PayloadAsUtf8(), State, SessionID});
        break;
    case DoubaoEvent::ConnectionFinished:
        SetState(EDoubaoRealtimeState::Disconnected);
        UE_LOG(LogDoubaoRealtime, Log, TEXT("ConnectionFinished"));
        break;
    case DoubaoEvent::SessionStarted:
        {
            const TSharedPtr<FJsonObject> Payload = FindPayloadObject(ParseJsonObject(Frame.PayloadAsUtf8()));
            DialogID = GetString(Payload, TEXT("dialog_id"));
            if (!Frame.SessionID.IsEmpty())
            {
                SessionID = Frame.SessionID;
            }
            SetState(EDoubaoRealtimeState::SessionActive);
            if (ResponsePlaybackState.IsValid())
            {
                ResponsePlaybackState->Reset();
            }
            ClearPendingChatResponses();
            bStaleAudioDropLogged = false;
            if (StreamingAudioPlayer.IsValid())
            {
                FString AudioError;
                if (!StreamingAudioPlayer->Initialize(this, GetDefault<UDoubaoRealtimeSettings>()->OutputSampleRate, AudioError))
                {
                    ReportError(Frame.Event, 0, AudioError, false);
                }
            }
            UE_LOG(LogDoubaoRealtime, Log, TEXT("SessionStarted SessionID=%s DialogID=%s"), *SessionID, *DialogID);
            OnSessionStarted.Broadcast(MakeSessionInfo(ConnectionID, SessionID, DialogID));
        }
        break;
    case DoubaoEvent::SessionFinished:
        ShutdownSessionAudio();
        UE_LOG(LogDoubaoRealtime, Log, TEXT("SessionFinished SessionID=%s"), *SessionID);
        OnSessionFinished.Broadcast(MakeSessionInfo(ConnectionID, SessionID, DialogID));
        SessionID.Reset();
        DialogID.Reset();
        SetState(EDoubaoRealtimeState::ConnectionStarted);
        break;
    case DoubaoEvent::SessionFailed:
        {
            ClearPendingChatResponses();
            const FString MessageText = Frame.PayloadAsUtf8();
            FDoubaoErrorInfo Error;
            Error.EventID = Frame.Event;
            Error.Message = MessageText;
            Error.State = State;
            Error.SessionID = SessionID;
            OnSessionFailed.Broadcast(Error);
            ReportError(Frame.Event, 0, MessageText);
        }
        break;
    case DoubaoEvent::UsageResponse:
        {
            const TSharedPtr<FJsonObject> Payload = FindPayloadObject(ParseJsonObject(Frame.PayloadAsUtf8()));
            FDoubaoUsageInfo Usage;
            Usage.InputTokens = GetInteger(Payload, TEXT("input_tokens"));
            Usage.OutputTokens = GetInteger(Payload, TEXT("output_tokens"));
            Usage.TotalTokens = GetInteger(Payload, TEXT("total_tokens"));
            OnUsage.Broadcast(Usage);
        }
        break;
    case DoubaoEvent::ChatResponse:
        {
            const TSharedPtr<FJsonObject> Payload = FindPayloadObject(ParseJsonObject(Frame.PayloadAsUtf8()));
            FDoubaoChatResult Result;
            Result.Content = GetString(Payload, TEXT("content"));
            Result.QuestionID = GetString(Payload, TEXT("question_id"));
            Result.ReplyID = GetString(Payload, TEXT("reply_id"));
            if (ChatResponseAggregator && ChatResponseAggregator->IsStale(Result.QuestionID, Result.ReplyID))
            {
                UE_LOG(LogDoubaoRealtime, Verbose,
                    TEXT("Ignoring stale ChatResponse ReplyID=%s"),
                    Result.ReplyID.IsEmpty() ? TEXT("<none>") : *Result.ReplyID);
                break;
            }
            OnChatText.Broadcast(Result);
            AppendChatFragment(Result);
        }
        break;
    case DoubaoEvent::ChatTextQueryConfirmed:
        UE_LOG(LogDoubaoRealtime, Verbose, TEXT("ChatTextQuery confirmed"));
        break;
    case DoubaoEvent::ChatEnded:
        {
            const TSharedPtr<FJsonObject> Payload = FindPayloadObject(ParseJsonObject(Frame.PayloadAsUtf8()));
            CompleteChatResponse(
                GetString(Payload, TEXT("question_id")),
                GetString(Payload, TEXT("reply_id")));
        }
        break;
    case DoubaoEvent::ASRInfo:
        UE_LOG(LogDoubaoRealtime, Log, TEXT("ASR Started"));
        OnASRStarted.Broadcast();
        break;
    case DoubaoEvent::ASRResponse:
        {
            const TSharedPtr<FJsonObject> Payload = FindPayloadObject(ParseJsonObject(Frame.PayloadAsUtf8()));
            FDoubaoASRResult Result;
            Result.Text = GetString(Payload, TEXT("text"));
            if (Result.Text.IsEmpty())
            {
                Result.Text = GetString(Payload, TEXT("content"));
            }
            Result.QuestionID = GetString(Payload, TEXT("question_id"));
            if (Payload.IsValid())
            {
                Payload->TryGetBoolField(TEXT("is_interim"), Result.bIsInterim);
            }
            OnASRText.Broadcast(Result);
        }
        break;
    case DoubaoEvent::ASREnded:
        UE_LOG(LogDoubaoRealtime, Log, TEXT("ASR Ended"));
        OnASREnded.Broadcast();
        break;
    case DoubaoEvent::TTSSentenceStart:
        {
            const TSharedPtr<FJsonObject> Payload = FindPayloadObject(ParseJsonObject(Frame.PayloadAsUtf8()));
            FDoubaoTTSInfo NewTTSInfo;
            NewTTSInfo.QuestionID = GetString(Payload, TEXT("question_id"));
            NewTTSInfo.ReplyID = GetString(Payload, TEXT("reply_id"));
            NewTTSInfo.Text = GetString(Payload, TEXT("text"));
            if (NewTTSInfo.Text.IsEmpty())
            {
                NewTTSInfo.Text = GetString(Payload, TEXT("content"));
            }
            if (ResponsePlaybackState.IsValid() &&
                !ResponsePlaybackState->BeginResponse(NewTTSInfo.QuestionID, NewTTSInfo.ReplyID))
            {
                UE_LOG(LogDoubaoRealtime, Log,
                    TEXT("Dropping stale TTS start after interrupt ReplyID=%s Generation=%llu"),
                    NewTTSInfo.ReplyID.IsEmpty() ? TEXT("<none>") : *NewTTSInfo.ReplyID,
                    ResponsePlaybackState->Generation);
                break;
            }
            ActiveTTSInfo = MoveTemp(NewTTSInfo);
            bStaleAudioDropLogged = false;
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("TTS Started ReplyID=%s Generation=%llu"),
                ActiveTTSInfo.ReplyID.IsEmpty() ? TEXT("<none>") : *ActiveTTSInfo.ReplyID,
                ResponsePlaybackState.IsValid() ? ResponsePlaybackState->Generation : 0);
            OnTTSStarted.Broadcast(ActiveTTSInfo);
        }
        break;
    case DoubaoEvent::TTSSentenceEnd:
        {
            const TSharedPtr<FJsonObject> Payload = FindPayloadObject(ParseJsonObject(Frame.PayloadAsUtf8()));
            const FString Text = GetString(Payload, TEXT("text"));
            if (!Text.IsEmpty())
            {
                ActiveTTSInfo.Text = Text;
            }
            OnTTSSentence.Broadcast(ActiveTTSInfo);
        }
        break;
    case DoubaoEvent::TTSResponse:
        if (ResponsePlaybackState.IsValid() && !ResponsePlaybackState->ShouldAcceptAudio())
        {
            if (!bStaleAudioDropLogged)
            {
                bStaleAudioDropLogged = true;
                UE_LOG(LogDoubaoRealtime, Log,
                    TEXT("Dropping stale TTS PCM after interrupt Generation=%llu"),
                    ResponsePlaybackState->Generation);
            }
            break;
        }
        ActiveTTSInfo.AudioBytesReceived += Frame.Payload.Num();
        if (StreamingAudioPlayer.IsValid())
        {
            StreamingAudioPlayer->QueuePcm16(Frame.Payload);
        }
        RefreshResponsePlaybackState();
        break;
    case DoubaoEvent::TTSEnded:
        if (ResponsePlaybackState.IsValid())
        {
            ResponsePlaybackState->MarkServerTTSEnded();
        }
        RefreshResponsePlaybackState();
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("TTS Ended Bytes=%d ServerTTSActive=false LocalAudioPlaying=%s BufferedPCMBytes=%d"),
            ActiveTTSInfo.AudioBytesReceived,
            ResponsePlaybackState.IsValid() && ResponsePlaybackState->bLocalAudioPlaying ? TEXT("true") : TEXT("false"),
            ResponsePlaybackState.IsValid() ? ResponsePlaybackState->BufferedPCMBytes : 0);
        OnTTSEnded.Broadcast(ActiveTTSInfo);
        break;
    default:
        UE_LOG(LogDoubaoRealtime, Verbose, TEXT("Ignoring unhandled protocol event %d"), Frame.Event);
        break;
    }
}

bool UDoubaoRealtimeSubsystem::SendJsonEvent(int32 EventID, const FString& JsonPayload, const FString& EventSessionID)
{
    if (!WebSocketClient.IsValid())
    {
        ReportError(EventID, 0, TEXT("WebSocket client is unavailable"));
        return false;
    }

    const TArray<uint8> Frame = FDoubaoBinaryProtocol::BuildJsonEvent(EventID, JsonPayload, EventSessionID);
    FString Error;
    if (!WebSocketClient->SendBinary(Frame, Error))
    {
        ReportError(EventID, 0, Error);
        return false;
    }
    return true;
}

bool UDoubaoRealtimeSubsystem::SendAudioEvent(TConstArrayView<uint8> PcmBytes)
{
    constexpr int32 ExpectedPayloadBytes = 640;
    if (PcmBytes.Num() != ExpectedPayloadBytes)
    {
        UE_LOG(LogDoubaoRealtime, Error, TEXT("Audio TaskRequest rejected: PayloadBytes=%d Expected=%d"),
            PcmBytes.Num(), ExpectedPayloadBytes);
        return false;
    }
    if (!WebSocketClient.IsValid() || SessionID.IsEmpty())
    {
        if (!bAudioSendFailureLogged)
        {
            bAudioSendFailureLogged = true;
            UE_LOG(LogDoubaoRealtime, Error,
                TEXT("Audio TaskRequest cannot send WebSocketValid=%s SessionID=%s"),
                WebSocketClient.IsValid() ? TEXT("true") : TEXT("false"),
                SessionID.IsEmpty() ? TEXT("<none>") : *SessionID);
        }
        return false;
    }

    const TArray<uint8> Frame = FDoubaoBinaryProtocol::BuildAudioEvent(DoubaoEvent::TaskRequest, PcmBytes, SessionID);
    FString Error;
    if (!WebSocketClient->SendBinary(Frame, Error))
    {
        if (!bAudioSendFailureLogged)
        {
            bAudioSendFailureLogged = true;
            ReportError(DoubaoEvent::TaskRequest, 0, Error, false);
        }
        return false;
    }

    ++AudioPacketsSent;
    if (!bAudioTaskRequestStarted)
    {
        bAudioTaskRequestStarted = true;
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("Audio TaskRequest started MessageType=AudioOnlyRequest Event=200 PayloadBytes=%d SessionID=%s"),
            PcmBytes.Num(), *SessionID);
    }
    return true;
}

bool UDoubaoRealtimeSubsystem::PumpMicrophonePackets(float DeltaTime)
{
    if (!IsSessionActive() || !MicrophoneCapture.IsValid() || !bIsTalking)
    {
        MicrophonePumpHandle.Reset();
        return false;
    }

    const FDoubaoMicrophoneStatistics CurrentStats = MicrophoneCapture->GetStatistics();
    const double Now = FPlatformTime::Seconds();
    constexpr double CaptureStartupTimeoutSeconds = 1.5;
    if (CurrentStats.CapturedFrames == 0 && Now - AudioCaptureStartTime >= CaptureStartupTimeoutSeconds)
    {
        if (!bCaptureRestartAttempted)
        {
            bCaptureRestartAttempted = true;
            UE_LOG(LogDoubaoRealtime, Warning,
                TEXT("AudioCapture produced zero frames for %.1fs; restarting the UE capture stream once"),
                CaptureStartupTimeoutSeconds);
            FString RestartError;
            if (MicrophoneCapture->Restart(RestartError))
            {
                AudioCaptureStartTime = Now;
                LastAudioStatisticsTime = Now;
                PreviousCapturedFrames = 0;
                PreviousCapturedSamples = 0;
                PreviousPcmBytesGenerated = 0;
                PreviousPacketsQueued = 0;
                PreviousPacketsDequeued = 0;
                UE_LOG(LogDoubaoRealtime, Log, TEXT("AudioCapture restart succeeded; waiting for callback frames"));
            }
            else
            {
                bCaptureStallReported = true;
                ReportError(DoubaoEvent::TaskRequest, 0,
                    FString::Printf(TEXT("AudioCapture restart failed: %s"), *RestartError), false);
            }
        }
        else if (!bCaptureStallReported)
        {
            bCaptureStallReported = true;
            ReportError(DoubaoEvent::TaskRequest, 0,
                TEXT("AudioCapture is active but produced zero callback frames after one restart"), false);
        }
    }

    DrainMicrophonePackets(8);
    LogAudioStatistics(false);
    return true;
}

int32 UDoubaoRealtimeSubsystem::DrainMicrophonePackets(int32 MaxPackets)
{
    if (!MicrophoneCapture.IsValid() || MaxPackets <= 0)
    {
        return 0;
    }

    TArray<uint8> Packet;
    int32 PacketsDequeuedThisCall = 0;
    while (PacketsDequeuedThisCall < MaxPackets && MicrophoneCapture->DequeuePacket(Packet))
    {
        SendAudioEvent(Packet);
        Packet.Reset();
        ++PacketsDequeuedThisCall;
    }
    return PacketsDequeuedThisCall;
}

void UDoubaoRealtimeSubsystem::LogAudioStatistics(bool bForce)
{
    if (!MicrophoneCapture.IsValid())
    {
        return;
    }

    const double Now = FPlatformTime::Seconds();
    const double Interval = Now - LastAudioStatisticsTime;
    if (!bForce && Interval < 1.0)
    {
        return;
    }

    const FDoubaoMicrophoneStatistics Stats = MicrophoneCapture->GetStatistics();
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("Microphone 1s Stats CapturedFrames=%llu CapturedSamples=%llu SourceSampleRate=%d NumChannels=%d PCMBytesGenerated=%llu PacketsQueued=%llu PacketsDequeued=%llu PacketsSent=%llu Interval=%.2fs"),
        Stats.CapturedFrames - PreviousCapturedFrames,
        Stats.CapturedSamples - PreviousCapturedSamples,
        Stats.SourceSampleRate,
        Stats.NumChannels,
        Stats.PcmBytesGenerated - PreviousPcmBytesGenerated,
        Stats.PacketsQueued - PreviousPacketsQueued,
        Stats.PacketsDequeued - PreviousPacketsDequeued,
        AudioPacketsSent - PreviousPacketsSent,
        Interval);

    PreviousCapturedFrames = Stats.CapturedFrames;
    PreviousCapturedSamples = Stats.CapturedSamples;
    PreviousPcmBytesGenerated = Stats.PcmBytesGenerated;
    PreviousPacketsQueued = Stats.PacketsQueued;
    PreviousPacketsDequeued = Stats.PacketsDequeued;
    PreviousPacketsSent = AudioPacketsSent;
    LastAudioStatisticsTime = Now;
}

void UDoubaoRealtimeSubsystem::StopAudioInput(bool bSendEndASR)
{
    const bool bWasTalking = bIsTalking;
    if (MicrophonePumpHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(MicrophonePumpHandle);
        MicrophonePumpHandle.Reset();
    }
    if (MicrophoneCapture.IsValid())
    {
        MicrophoneCapture->Stop();
        DrainMicrophonePackets(MAX_int32);
        if (bWasTalking)
        {
            LogAudioStatistics(true);
        }
        MicrophoneCapture->DiscardPendingPackets();
    }
    bIsTalking = false;
    if (bSendEndASR && bWasTalking && IsSessionActive() && RuntimeInputMode == EDoubaoInputMode::PushToTalk)
    {
        if (SendJsonEvent(DoubaoEvent::EndASR, TEXT("{}"), SessionID))
        {
            UE_LOG(LogDoubaoRealtime, Log, TEXT("EndASR Sent Event=400 SessionID=%s"), *SessionID);
        }
    }
    else if (bSendEndASR)
    {
        UE_LOG(LogDoubaoRealtime, Warning,
            TEXT("EndASR skipped bWasTalking=%s SessionActive=%s InputMode=%s"),
            bWasTalking ? TEXT("true") : TEXT("false"),
            IsSessionActive() ? TEXT("true") : TEXT("false"),
            InputModeToString(RuntimeInputMode));
    }
}

void UDoubaoRealtimeSubsystem::ShutdownSessionAudio()
{
    ClearPendingChatResponses();
    StopAudioInput(false);
    if (MicrophoneCapture.IsValid())
    {
        MicrophoneCapture->Shutdown();
    }
    if (StreamingAudioPlayer.IsValid())
    {
        StreamingAudioPlayer->Shutdown();
    }
    if (ResponsePlaybackState.IsValid())
    {
        ResponsePlaybackState->Reset();
    }
    bStaleAudioDropLogged = false;
    ActiveTTSInfo = FDoubaoTTSInfo();
}

void UDoubaoRealtimeSubsystem::AppendChatFragment(const FDoubaoChatResult& Fragment)
{
    if (!ChatResponseAggregator)
    {
        return;
    }

    if (Fragment.ReplyID.IsEmpty())
    {
        UE_LOG(LogDoubaoRealtime, Warning, TEXT("ChatResponse cannot be aggregated without ReplyID"));
        return;
    }

    bool bStarted = false;
    if (ChatResponseAggregator->Append(Fragment, bStarted) && bStarted)
    {
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("ChatResponse Started ReplyID=%s QuestionID=%s"),
            *Fragment.ReplyID,
            Fragment.QuestionID.IsEmpty() ? TEXT("<none>") : *Fragment.QuestionID);
    }
}

void UDoubaoRealtimeSubsystem::CompleteChatResponse(const FString& QuestionID, const FString& ReplyID)
{
    if (!ChatResponseAggregator)
    {
        return;
    }
    if (ReplyID.IsEmpty())
    {
        UE_LOG(LogDoubaoRealtime, Warning, TEXT("ChatEnded cannot complete a response without ReplyID"));
        return;
    }
    if (ChatResponseAggregator->IsStale(QuestionID, ReplyID))
    {
        UE_LOG(LogDoubaoRealtime, Verbose, TEXT("Ignoring stale ChatEnded ReplyID=%s"), *ReplyID);
        return;
    }

    FDoubaoChatResult Result;
    int32 FragmentCount = 0;
    if (!ChatResponseAggregator->Complete(QuestionID, ReplyID, Result, FragmentCount))
    {
        return;
    }

    if (FragmentCount == 0)
    {
        UE_LOG(LogDoubaoRealtime, Warning,
            TEXT("ChatEnded received without ChatResponse fragments ReplyID=%s QuestionID=%s"),
            *ReplyID,
            QuestionID.IsEmpty() ? TEXT("<none>") : *QuestionID);
    }
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("ChatCompleted ReplyID=%s QuestionID=%s Fragments=%d Characters=%d"),
        *Result.ReplyID,
        Result.QuestionID.IsEmpty() ? TEXT("<none>") : *Result.QuestionID,
        FragmentCount,
        Result.Content.Len());
    OnChatCompleted.Broadcast(Result);
}

void UDoubaoRealtimeSubsystem::ClearPendingChatResponses()
{
    if (ChatResponseAggregator)
    {
        ChatResponseAggregator->Clear();
    }
}

void UDoubaoRealtimeSubsystem::ReportError(int32 EventID, int32 StatusCode, const FString& Message, bool bEnterErrorState)
{
    if (bEnterErrorState)
    {
        SetState(EDoubaoRealtimeState::Error);
    }

    FDoubaoErrorInfo Error;
    Error.EventID = EventID;
    Error.StatusCode = StatusCode;
    Error.Message = Message;
    Error.State = State;
    Error.SessionID = SessionID;
    UE_LOG(LogDoubaoRealtime, Error, TEXT("Event=%d Status=%d Message=%s State=%d SessionID=%s"),
        EventID, StatusCode, *Message, static_cast<int32>(State), SessionID.IsEmpty() ? TEXT("<none>") : *SessionID);
    OnError.Broadcast(Error);
}

void UDoubaoRealtimeSubsystem::SetState(EDoubaoRealtimeState NewState)
{
    if (State == NewState)
    {
        return;
    }

    const EDoubaoRealtimeState PreviousState = State;
    State = NewState;
    OnStateChanged.Broadcast(PreviousState, NewState);
}
