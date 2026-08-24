#include "DoubaoRealtimeSubsystem.h"

#include "DoubaoRealtimeLog.h"
#include "DoubaoRealtimeSettings.h"
#include "Audio/DoubaoAudioResampler.h"
#include "Audio/DoubaoMicrophoneCapture.h"
#include "Audio/DoubaoStreamingAudioPlayer.h"
#include "ASR/DoubaoASRState.h"
#include "Chat/DoubaoChatResponseAggregator.h"
#include "PTT/DoubaoPTTTurnController.h"
#include "PTT/DoubaoNoContentReset.h"
#include "PTT/DoubaoNoContentRecovery.h"
#include "PTT/DoubaoPTTAudioDiagnostics.h"
#include "Recovery/DoubaoSessionRecovery.h"
#include "Session/DoubaoLocalConversationPause.h"
#include "VAD/DoubaoVoiceActivityDetector.h"
#include "Network/DoubaoWebSocketClient.h"
#include "Network/DoubaoReconnectPolicy.h"
#include "Protocol/DoubaoBinaryProtocol.h"
#include "Diagnostics/DoubaoJsonSanitizer.h"
#include "Diagnostics/DoubaoTransportDiagnostics.h"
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

    FString FormatHeaderBytes(TConstArrayView<uint8> Data)
    {
        constexpr int32 MaxHeaderBytes = 12;
        const int32 Count = FMath::Min(Data.Num(), MaxHeaderBytes);
        FString Result;
        for (int32 Index = 0; Index < Count; ++Index)
        {
            if (!Result.IsEmpty())
            {
                Result += TEXT(" ");
            }
            Result += FString::Printf(TEXT("%02X"), Data[Index]);
        }
        return Result.IsEmpty() ? TEXT("<none>") : Result;
    }
}

UDoubaoRealtimeSubsystem::UDoubaoRealtimeSubsystem()
    : RecoveryState(EDoubaoSessionRecoveryState::None)
    , RecoveryReason(EDoubaoSessionRecoveryReason::None)
{
}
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
    RuntimeLocalInputControlMode = Settings->LocalInputControlMode;
    RuntimeSpeechStartRmsThreshold = Settings->SpeechStartRmsThreshold;
    RuntimeSpeechEndRmsThreshold = Settings->SpeechEndRmsThreshold;
    RuntimeSpeechStartConfirmMs = Settings->SpeechStartConfirmMs;
    RuntimeSpeechEndSilenceMs = Settings->SpeechEndSilenceMs;
    RuntimePreRollMs = Settings->PreRollMs;
    RuntimeMinSpeechDurationMs = Settings->MinSpeechDurationMs;
    bRuntimeEnableVoiceBargeIn = Settings->bEnableVoiceBargeIn;
    RuntimeBargeInStartRmsThreshold = Settings->BargeInStartRmsThreshold;
    RuntimeBargeInConfirmMs = Settings->BargeInConfirmMs;
    AudioResampler = MakeShared<FDoubaoAudioResampler>();
    MicrophoneCapture = MakeShared<FDoubaoMicrophoneCapture>();
    StreamingAudioPlayer = MakeShared<FDoubaoStreamingAudioPlayer>();
    ResponsePlaybackState = MakeShared<FDoubaoResponsePlaybackState>();
    ChatResponseAggregator = MakeShared<FDoubaoChatResponseAggregator>();
    ASRState = MakeShared<FDoubaoASRState>();
    PTTTurnController = MakeShared<FDoubaoPTTTurnController>();
    NoContentReset = MakeShared<FDoubaoNoContentReset>();
    NoContentRecovery = MakeShared<FDoubaoNoContentRecovery>();
    VoiceActivityDetector = MakeShared<FDoubaoVoiceActivityDetector>();
    LocalConversationPause = MakeShared<FDoubaoLocalConversationPause>();
    ConfigureVoiceActivityDetector();
    PTTDiagnostics = MakeShared<FDoubaoPTTAudioDiagnostics>();
    OutboundSequence = MakeShared<FDoubaoOutboundSequence>();
    InboundTransportDiagnostics = MakeShared<FDoubaoInboundTransportDiagnostics>();
    TransportTurnDiagnostics = MakeShared<FDoubaoTransportTurnDiagnostics>();
    ResponsePlaybackPumpHandle = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateUObject(this, &UDoubaoRealtimeSubsystem::PumpResponsePlayback), 0.05f);

    UE_LOG(LogDoubaoRealtime, Log, TEXT("Doubao Realtime subsystem initialized"));
}

void UDoubaoRealtimeSubsystem::Deinitialize()
{
    StopRecoveryTicker();
    RecoveryState = EDoubaoSessionRecoveryState::None;
    RecoveryReason = EDoubaoSessionRecoveryReason::None;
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
    ASRState.Reset();
    PTTTurnController.Reset();
    NoContentReset.Reset();
    NoContentRecovery.Reset();
    VoiceActivityDetector.Reset();
    LocalConversationPause.Reset();
    PTTDiagnostics.Reset();
    OutboundSequence.Reset();
    InboundTransportDiagnostics.Reset();
    TransportTurnDiagnostics.Reset();
    WebSocketClient.Reset();
    UE_LOG(LogDoubaoRealtime, Log, TEXT("Doubao Realtime subsystem deinitialized"));
    Super::Deinitialize();
}

void UDoubaoRealtimeSubsystem::Connect()
{
    bRestoreSessionAfterReconnect = false;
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
    if (OutboundSequence.IsValid())
    {
        OutboundSequence->Reset();
    }
    if (InboundTransportDiagnostics.IsValid())
    {
        InboundTransportDiagnostics->Reset();
    }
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
        [WeakThis](const FDoubaoWebSocketLevelZeroFrame& Frame)
        {
            if (WeakThis.IsValid())
            {
                WeakThis->HandleLevelZeroWebSocketFrame(Frame);
            }
        },
        [WeakThis](FDoubaoCompletedWebSocketMessage&& Message)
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
    bRestoreSessionAfterReconnect = false;
    ResetLocalSessionPause(true);
    StopRecoveryTicker();
    RecoveryState = EDoubaoSessionRecoveryState::None;
    RecoveryReason = EDoubaoSessionRecoveryReason::None;
    RecoveryOldSessionID.Reset();
    RecoveryNewSessionID.Reset();
    RecoveryFailureReason.Reset();
    AutomaticRecoveryAttempts = 0;
    if (NoContentRecovery.IsValid())
    {
        NoContentRecovery->ResetAll();
    }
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

    if (RecoveryState == EDoubaoSessionRecoveryState::None &&
        !bRestoreSessionAfterReconnect && LocalConversationPause.IsValid())
    {
        const bool bWasPaused = LocalConversationPause->IsPaused();
        LocalConversationPause->BeginUserSession();
        if (bWasPaused)
        {
            OnSessionPauseChanged.Broadcast(false);
        }
    }
    ClearASRState();
    ResetPTTTurnState();
    const UDoubaoRealtimeSettings* Settings = GetDefault<UDoubaoRealtimeSettings>();
    SessionID = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
    DialogID.Reset();

    FDoubaoSessionPayloadConfig PayloadConfig;
    PayloadConfig.BotName = RuntimeBotName;
    PayloadConfig.SystemRole = RuntimeSystemRole;
    PayloadConfig.SpeakingStyle = RuntimeSpeakingStyle;
    const EDoubaoInputMode ServerInputMode = IsVoiceActivityMode()
        ? EDoubaoInputMode::PushToTalk
        : RuntimeInputMode;
    PayloadConfig.InputMode = InputModeToString(ServerInputMode);
    PayloadConfig.Model = Settings->Model;
    PayloadConfig.Speaker = RuntimeSpeaker;
    PayloadConfig.OutputSampleRate = Settings->OutputSampleRate;
    PayloadConfig.SpeechRate = Settings->SpeechRate;
    PayloadConfig.LoudnessRate = Settings->LoudnessRate;
    PayloadConfig.bEnableLoudnessNormalization = Settings->bEnableLoudnessNormalization;
    PayloadConfig.bEnableConversationTruncate = Settings->bEnableConversationTruncate;
    PayloadConfig.bEnableWebSearch = Settings->bEnableWebSearch;

    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("StartSession Runtime Config ServerInputMode=%s LocalInputControlMode=%s SessionID=%s"),
        InputModeToString(ServerInputMode),
        IsVoiceActivityMode() ? TEXT("VoiceActivity") : TEXT("PushToTalk"), *SessionID);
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
    ClearASRState();
    ResetPTTTurnState();
    SetState(EDoubaoRealtimeState::SessionFinishing);
    if (SendJsonEvent(DoubaoEvent::FinishSession, TEXT("{}"), SessionID))
    {
        UE_LOG(LogDoubaoRealtime, Log, TEXT("FinishSession Sent SessionID=%s"), *SessionID);
    }
}

bool UDoubaoRealtimeSubsystem::IsSessionPaused() const
{
    return LocalConversationPause.IsValid() && LocalConversationPause->IsPaused();
}

void UDoubaoRealtimeSubsystem::PauseSession()
{
    if (!IsSessionActive() || SessionID.IsEmpty())
    {
        UE_LOG(LogDoubaoRealtime, Warning, TEXT("PauseSession ignored Reason=NoActiveSession"));
        return;
    }
    if (IsSessionPaused())
    {
        UE_LOG(LogDoubaoRealtime, Log, TEXT("PauseSession ignored: AlreadyPaused"));
        return;
    }

    RefreshResponsePlaybackState();
    const EDoubaoPTTTurnState TurnState = PTTTurnController.IsValid()
        ? PTTTurnController->GetState() : EDoubaoPTTTurnState::Idle;
    const bool bHasActiveTurn = PTTTurnController.IsValid() &&
        (PTTTurnController->IsCapturingOrStopPending() ||
            PTTTurnController->IsAwaitingASRCompletion());
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("SESSION LOCAL PAUSE REQUEST SessionID=%s Turn=%llu PTTState=%s LocalInputControlMode=%s Capture=%s Upload=%s ServerTTSActive=%s LocalAudioPlaying=%s"),
        *SessionID,
        PTTTurnController.IsValid() ? PTTTurnController->GetTurnID() : 0,
        DoubaoPTTTurnStateToString(TurnState),
        IsVoiceActivityMode() ? TEXT("VoiceActivity") : TEXT("PushToTalk"),
        MicrophoneCapture.IsValid() && MicrophoneCapture->IsCapturing() ? TEXT("true") : TEXT("false"),
        MicrophoneCapture.IsValid() && MicrophoneCapture->IsAudioUploadEnabled() ? TEXT("true") : TEXT("false"),
        ResponsePlaybackState.IsValid() && ResponsePlaybackState->bServerTTSActive ? TEXT("true") : TEXT("false"),
        ResponsePlaybackState.IsValid() && ResponsePlaybackState->bLocalAudioPlaying ? TEXT("true") : TEXT("false"));

    LocalConversationPause->Pause(bHasActiveTurn);
    OnSessionPauseChanged.Broadcast(true);
    if (MicrophoneCapture.IsValid())
    {
        MicrophoneCapture->SetAudioUploadEnabled(false);
    }

    if (PTTTurnController.IsValid() && PTTTurnController->IsCapturingOrStopPending())
    {
        const uint64 TurnID = PTTTurnController->GetTurnID();
        if (IsVoiceActivityMode())
        {
            FinalizeVoiceActivityTurn();
        }
        else
        {
            FinalizeStopTalking();
        }
        if (PTTTurnController->IsAwaitingASRCompletion())
        {
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("SESSION LOCAL PAUSE PENDING Turn=%llu Reason=ActiveASRTurn"), TurnID);
        }
        else
        {
            LocalConversationPause->CompleteTurn();
            if (VoiceActivityDetector.IsValid())
            {
                VoiceActivityDetector->StartListening();
            }
            LogLocalSessionPaused(TEXT("ActiveTurnFinalizeFailed"));
        }
        return;
    }

    if (VoiceActivityDetector.IsValid())
    {
        if (PTTTurnController.IsValid() && PTTTurnController->IsAwaitingASRCompletion())
        {
            VoiceActivityDetector->MarkAwaitingASRCompletion();
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("SESSION LOCAL PAUSE PENDING Turn=%llu Reason=ActiveASRTurn"),
                PTTTurnController->GetTurnID());
            return;
        }
        VoiceActivityDetector->StartListening();
    }
    LogLocalSessionPaused(TEXT("NoActiveTurn"));
}

void UDoubaoRealtimeSubsystem::ResumeSession()
{
    if (!IsSessionPaused())
    {
        UE_LOG(LogDoubaoRealtime, Log, TEXT("ResumeSession ignored: NotPaused"));
        return;
    }
    if (!IsSessionActive() || SessionID.IsEmpty())
    {
        UE_LOG(LogDoubaoRealtime, Warning, TEXT("ResumeSession ignored Reason=NoActiveSession"));
        return;
    }

    LocalConversationPause->Resume();
    if (MicrophoneCapture.IsValid())
    {
        MicrophoneCapture->SetAudioUploadEnabled(false);
    }
    if (IsVoiceActivityMode() && VoiceActivityDetector.IsValid())
    {
        if (PTTTurnController.IsValid() && PTTTurnController->IsAwaitingASRCompletion())
        {
            VoiceActivityDetector->MarkAwaitingASRCompletion();
        }
        else
        {
            VoiceActivityDetector->StartListening();
        }
    }
    OnSessionPauseChanged.Broadcast(false);
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("SESSION LOCAL RESUMED SessionID=%s LocalInputControlMode=%s Capture=%s Upload=false VADState=%s"),
        *SessionID,
        IsVoiceActivityMode() ? TEXT("VoiceActivity") : TEXT("PushToTalk"),
        MicrophoneCapture.IsValid() && MicrophoneCapture->IsCapturing() ? TEXT("true") : TEXT("false"),
        VoiceActivityDetector.IsValid()
            ? DoubaoVoiceActivityStateToString(VoiceActivityDetector->GetState()) : TEXT("Disabled"));
}

void UDoubaoRealtimeSubsystem::SetSessionPaused(bool bPaused)
{
    if (bPaused)
    {
        PauseSession();
    }
    else
    {
        ResumeSession();
    }
}

void UDoubaoRealtimeSubsystem::ToggleSessionPause()
{
    SetSessionPaused(!IsSessionPaused());
}

void UDoubaoRealtimeSubsystem::ResetLocalSessionPause(bool bBroadcastChange)
{
    if (!LocalConversationPause.IsValid())
    {
        return;
    }
    const bool bWasPaused = LocalConversationPause->IsPaused();
    LocalConversationPause->EndSession();
    if (bWasPaused && bBroadcastChange)
    {
        OnSessionPauseChanged.Broadcast(false);
    }
}

void UDoubaoRealtimeSubsystem::LogLocalSessionPaused(const TCHAR* Reason) const
{
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("SESSION LOCAL PAUSED SessionID=%s Reason=%s Capture=%s Upload=false VADTurnCreation=false"),
        SessionID.IsEmpty() ? TEXT("<none>") : *SessionID,
        Reason,
        MicrophoneCapture.IsValid() && MicrophoneCapture->IsCapturing() ? TEXT("true") : TEXT("false"));
}

void UDoubaoRealtimeSubsystem::StartTalking()
{
    if (IsSessionPaused())
    {
        UE_LOG(LogDoubaoRealtime, Warning, TEXT("StartTalking ignored Reason=SessionPaused"));
        return;
    }
    if (IsVoiceActivityMode())
    {
        UE_LOG(LogDoubaoRealtime, Warning,
            TEXT("StartTalking ignored: LocalInputControlMode=VoiceActivity owns audio turns"));
        return;
    }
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

    if (RecoveryState != EDoubaoSessionRecoveryState::None)
    {
        if (RecoveryReason == EDoubaoSessionRecoveryReason::FirstNoContent &&
            NoContentRecovery.IsValid())
        {
            NoContentRecovery->DeferPTTStart();
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("PTT START DEFERRED Reason=SessionRefresh RecoveryReason=%s OldSessionID=%s"),
                DoubaoSessionRecoveryReasonToString(RecoveryReason),
                RecoveryOldSessionID.IsEmpty() ? TEXT("<none>") : *RecoveryOldSessionID);
        }
        else
        {
            UE_LOG(LogDoubaoRealtime, Warning,
                TEXT("StartTalking rejected Reason=SessionRecoveryInProgress RecoveryState=%s RecoveryReason=%s"),
                DoubaoSessionRecoveryStateToString(RecoveryState),
                DoubaoSessionRecoveryReasonToString(RecoveryReason));
        }
        return;
    }
    if (!IsSessionActive())
    {
        ReportError(DoubaoEvent::TaskRequest, 0, TEXT("StartTalking requires an active session"), false);
        return;
    }
    if (RuntimeInputMode == EDoubaoInputMode::PushToTalk && NoContentReset.IsValid())
    {
        double RemainingMilliseconds = 0.0;
        if (NoContentReset->RequestStart(FPlatformTime::Seconds(), RemainingMilliseconds) ==
            EDoubaoBarrierStartResult::Deferred)
        {
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("PTT START DEFERRED Reason=NoContentResetBarrier PreviousTurn=%llu RemainingMs=%.1f"),
                NoContentReset->GetSourceTurnID(), RemainingMilliseconds);
            return;
        }
    }
    if (RuntimeInputMode == EDoubaoInputMode::PushToTalk && PTTTurnController.IsValid() &&
        PTTTurnController->GetState() != EDoubaoPTTTurnState::Idle)
    {
        const EDoubaoPTTTurnState TurnState = PTTTurnController->GetState();
        if (TurnState == EDoubaoPTTTurnState::StopPendingMinDuration)
        {
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("StartTalking ignored: PTT stop pending minimum duration Turn=%llu"),
                PTTTurnController->GetTurnID());
        }
        else if (TurnState == EDoubaoPTTTurnState::AwaitingASRCompletion)
        {
            UE_LOG(LogDoubaoRealtime, Warning,
                TEXT("StartTalking rejected: Previous ASR turn still awaiting completion Turn=%llu"),
                PTTTurnController->GetTurnID());
        }
        else
        {
            UE_LOG(LogDoubaoRealtime, Warning,
                TEXT("StartTalking ignored: Already talking Turn=%llu"),
                PTTTurnController->GetTurnID());
        }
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
        InterruptCurrentResponseInternal(true, TEXT("PushToTalk"));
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
    MicrophoneCapture->SetAudioUploadEnabled(true);
    const bool bPreviousTalking = bIsTalking;
    if (!BeginAudioTurn())
    {
        MicrophoneCapture->Stop();
        return;
    }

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
    if (IsVoiceActivityMode())
    {
        UE_LOG(LogDoubaoRealtime, Warning,
            TEXT("StopTalking ignored: LocalInputControlMode=VoiceActivity owns audio turns"));
        return;
    }
    const bool bMicrophoneValid = MicrophoneCapture.IsValid();
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("StopTalking Enter bIsTalking before=%s SessionActive=%s InputMode=%s PTTState=%s Turn=%llu CaptureActive=%s AudioUploadEnabled=%s"),
        bIsTalking ? TEXT("true") : TEXT("false"),
        IsSessionActive() ? TEXT("true") : TEXT("false"),
        InputModeToString(RuntimeInputMode),
        PTTTurnController.IsValid() ? DoubaoPTTTurnStateToString(PTTTurnController->GetState()) : TEXT("<none>"),
        PTTTurnController.IsValid() ? PTTTurnController->GetTurnID() : 0,
        bMicrophoneValid && MicrophoneCapture->IsCapturing() ? TEXT("true") : TEXT("false"),
        bMicrophoneValid && MicrophoneCapture->IsAudioUploadEnabled() ? TEXT("true") : TEXT("false"));
    if (RuntimeInputMode == EDoubaoInputMode::PushToTalk && NoContentRecovery.IsValid() &&
        NoContentRecovery->CancelDeferredPTTStart())
    {
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("PTT DEFERRED START CANCELLED Reason=SessionRefresh OldSessionID=%s"),
            RecoveryOldSessionID.IsEmpty() ? TEXT("<none>") : *RecoveryOldSessionID);
        return;
    }
    if (RuntimeInputMode == EDoubaoInputMode::PushToTalk && NoContentReset.IsValid() &&
        NoContentReset->CancelDeferredStart())
    {
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("PTT DEFERRED START CANCELLED PreviousTurn=%llu SessionID=%s"),
            NoContentReset->GetSourceTurnID(), SessionID.IsEmpty() ? TEXT("<none>") : *SessionID);
        return;
    }
    if (RuntimeInputMode != EDoubaoInputMode::PushToTalk || !PTTTurnController.IsValid())
    {
        StopAudioInput(true);
        return;
    }

    const EDoubaoPTTTurnState TurnState = PTTTurnController->GetState();
    if (TurnState == EDoubaoPTTTurnState::StopPendingMinDuration ||
        TurnState == EDoubaoPTTTurnState::AwaitingASRCompletion ||
        TurnState == EDoubaoPTTTurnState::Idle)
    {
        UE_LOG(LogDoubaoRealtime, Verbose,
            TEXT("StopTalking ignored: PTT State=%s Turn=%llu"),
            DoubaoPTTTurnStateToString(TurnState),
            PTTTurnController->GetTurnID());
        return;
    }

    const double Now = FPlatformTime::Seconds();
    if (PTTDiagnostics.IsValid())
    {
        PTTDiagnostics->StopRequestedTime = Now;
    }
    const UDoubaoRealtimeSettings* Settings = GetDefault<UDoubaoRealtimeSettings>();
    const double MinimumDuration = FMath::Clamp(
        static_cast<double>(Settings->MinPushToTalkDurationSeconds), 1.0, 3.0);
    if (!PTTTurnController->RequestStop(Now, MinimumDuration))
    {
        const double Elapsed = Now - PTTTurnController->GetStartTime();
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("PTT Early Stop Requested Turn=%llu Elapsed=%.2fs Minimum=%.2fs Remaining=%.2fs"),
            PTTTurnController->GetTurnID(), Elapsed, MinimumDuration,
            FMath::Max(0.0, MinimumDuration - Elapsed));
        return;
    }

    FinalizeStopTalking();
}

bool UDoubaoRealtimeSubsystem::IsVoiceActivityMode() const
{
    return RuntimeLocalInputControlMode == EDoubaoLocalInputControlMode::VoiceActivity;
}

void UDoubaoRealtimeSubsystem::ConfigureVoiceActivityDetector()
{
    if (!VoiceActivityDetector.IsValid())
    {
        return;
    }
    FDoubaoVoiceActivityConfig Config;
    Config.SpeechStartRmsThreshold = RuntimeSpeechStartRmsThreshold;
    Config.SpeechEndRmsThreshold = RuntimeSpeechEndRmsThreshold;
    Config.SpeechStartConfirmMs = RuntimeSpeechStartConfirmMs;
    Config.SpeechEndSilenceMs = RuntimeSpeechEndSilenceMs;
    Config.PreRollMs = RuntimePreRollMs;
    Config.MinSpeechDurationMs = RuntimeMinSpeechDurationMs;
    Config.BargeInStartRmsThreshold = RuntimeBargeInStartRmsThreshold;
    Config.BargeInConfirmMs = RuntimeBargeInConfirmMs;
    VoiceActivityDetector->Configure(Config);
}

bool UDoubaoRealtimeSubsystem::BeginAudioTurn()
{
    if (IsSessionPaused())
    {
        return false;
    }
    const bool bTrackClientTurn = RuntimeInputMode == EDoubaoInputMode::PushToTalk || IsVoiceActivityMode();
    if (bTrackClientTurn &&
        (!PTTTurnController.IsValid() || PTTTurnController->GetState() != EDoubaoPTTTurnState::Idle))
    {
        return false;
    }

    const double Now = FPlatformTime::Seconds();
    if (bTrackClientTurn && !PTTTurnController->Begin(Now))
    {
        return false;
    }
    bIsTalking = true;
    bAudioTaskRequestStarted = false;
    bAudioSendFailureLogged = false;
    bCaptureRestartAttempted = false;
    bCaptureStallReported = false;
    AudioPacketsSent = 0;
    AudioSummaryFirstTxSequence = 0;
    LastAudioStatisticsTime = Now;
    AudioCaptureStartTime = Now;
    const FDoubaoMicrophoneStatistics Stats = MicrophoneCapture.IsValid()
        ? MicrophoneCapture->GetStatistics()
        : FDoubaoMicrophoneStatistics();
    PreviousCapturedFrames = Stats.CapturedFrames;
    PreviousCapturedSamples = Stats.CapturedSamples;
    PreviousPcmBytesGenerated = Stats.PcmBytesGenerated;
    PreviousPacketsQueued = Stats.PacketsQueued;
    PreviousPacketsDequeued = Stats.PacketsDequeued;
    PreviousPacketsSent = 0;

    if (!bTrackClientTurn)
    {
        return true;
    }

    const uint64 TurnID = PTTTurnController->GetTurnID();
    if (ASRState.IsValid())
    {
        ASRState->BeginTurn(TurnID);
    }
    if (PTTDiagnostics.IsValid())
    {
        PTTDiagnostics->BeginTurn(TurnID, Now);
    }
    if (TransportTurnDiagnostics.IsValid())
    {
        const uint64 CurrentInboundSequence = InboundTransportDiagnostics.IsValid()
            ? InboundTransportDiagnostics->InboundWebSocketFrameSequence
            : 0;
        TransportTurnDiagnostics->BeginTurn(TurnID, CurrentInboundSequence, Now);
    }
    return true;
}

bool UDoubaoRealtimeSubsystem::StartVoiceActivityListening()
{
    if (!IsVoiceActivityMode() || !IsSessionActive() || !MicrophoneCapture.IsValid() ||
        !AudioResampler.IsValid() || !VoiceActivityDetector.IsValid())
    {
        return false;
    }

    ConfigureVoiceActivityDetector();
    FString Error;
    if (!MicrophoneCapture->Start(*AudioResampler, Error))
    {
        ReportError(DoubaoEvent::TaskRequest, 0, Error, false);
        return false;
    }
    MicrophoneCapture->SetAudioUploadEnabled(false);
    VoiceActivityDetector->StartListening();
    bIsTalking = false;
    bVADSuppressionLogged = false;
    bBargeInCommittedForCurrentTurn = false;
    BargeInCandidateStartTime = 0.0;
    AudioCaptureStartTime = FPlatformTime::Seconds();
    LastAudioStatisticsTime = AudioCaptureStartTime;
    LastVADStatisticsTime = AudioCaptureStartTime;
    const FDoubaoMicrophoneStatistics Stats = MicrophoneCapture->GetStatistics();
    PreviousCapturedFrames = Stats.CapturedFrames;
    PreviousCapturedSamples = Stats.CapturedSamples;
    PreviousPcmBytesGenerated = Stats.PcmBytesGenerated;
    PreviousPacketsQueued = Stats.PacketsQueued;
    PreviousPacketsDequeued = Stats.PacketsDequeued;
    PreviousPacketsSent = AudioPacketsSent;
    if (!MicrophonePumpHandle.IsValid())
    {
        MicrophonePumpHandle = FTSTicker::GetCoreTicker().AddTicker(
            FTickerDelegate::CreateUObject(this, &UDoubaoRealtimeSubsystem::PumpMicrophonePackets), 0.01f);
    }
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("VOICE ACTIVITY MODE ENABLED SessionID=%s ServerInputMode=push_to_talk Capture=true Upload=false"),
        *SessionID);
    if (IsSessionPaused())
    {
        LogLocalSessionPaused(TEXT("SessionStartedWhilePaused"));
    }
    else
    {
        UE_LOG(LogDoubaoRealtime, Log, TEXT("VAD LISTENING SessionID=%s"), *SessionID);
    }
    return true;
}

bool UDoubaoRealtimeSubsystem::IsVoiceActivityTriggerSuppressed() const
{
    const bool bBarrierActive = NoContentReset.IsValid() &&
        NoContentReset->IsBlocking(FPlatformTime::Seconds());
    return IsSessionPaused() || RecoveryState != EDoubaoSessionRecoveryState::None || bBarrierActive;
}

bool UDoubaoRealtimeSubsystem::IsTTSPlaybackActive() const
{
    return ResponsePlaybackState.IsValid() &&
        (ResponsePlaybackState->bServerTTSActive || ResponsePlaybackState->bLocalAudioPlaying ||
            ResponsePlaybackState->BufferedPCMBytes > 0);
}

void UDoubaoRealtimeSubsystem::ProcessVoiceActivityPacket(TConstArrayView<uint8> Packet)
{
    if (!VoiceActivityDetector.IsValid())
    {
        return;
    }
    const bool bTTSActive = IsTTSPlaybackActive();
    const bool bBargeInProfile = bTTSActive && bRuntimeEnableVoiceBargeIn && IsSessionActive() &&
        PTTTurnController.IsValid() && PTTTurnController->GetState() == EDoubaoPTTTurnState::Idle;
    const bool bSuppressed = IsVoiceActivityTriggerSuppressed() ||
        (bTTSActive && !bBargeInProfile);
    const FDoubaoVoiceActivityFrameResult Result =
        VoiceActivityDetector->ProcessFrame(Packet, bSuppressed, bBargeInProfile);
    const double Now = FPlatformTime::Seconds();
    if (Now - LastVADStatisticsTime >= 1.0)
    {
        LastVADStatisticsTime = Now;
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("VAD FRAME STATS RMS=%.5f ThresholdStart=%.5f ThresholdEnd=%.5f BargeInThreshold=%.5f State=%s Capture=true Upload=%s"),
            Result.Rms,
            VoiceActivityDetector->GetConfig().SpeechStartRmsThreshold,
            VoiceActivityDetector->GetConfig().SpeechEndRmsThreshold,
            VoiceActivityDetector->GetConfig().BargeInStartRmsThreshold,
            DoubaoVoiceActivityStateToString(VoiceActivityDetector->GetState()),
            MicrophoneCapture.IsValid() && MicrophoneCapture->IsAudioUploadEnabled() ? TEXT("true") : TEXT("false"));
    }
    if (Result.bBargeInCandidateStarted)
    {
        BargeInCandidateStartTime = Now;
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("VAD BARGE-IN CANDIDATE Start RMS=%.5f Threshold=%.5f AccumulatedMs=%d"),
            Result.Rms, VoiceActivityDetector->GetConfig().BargeInStartRmsThreshold,
            FDoubaoVoiceActivityDetector::FrameMs);
    }
    if (Result.bBargeInCandidateCancelled)
    {
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("VAD BARGE-IN CANDIDATE Cancel RMS=%.5f Threshold=%.5f AccumulatedMs=%d"),
            Result.Rms, VoiceActivityDetector->GetConfig().BargeInStartRmsThreshold,
            Result.CandidateAccumulatedMs);
        BargeInCandidateStartTime = 0.0;
    }
    if (Result.bSpeechSuppressed && bTTSActive && !bVADSuppressionLogged)
    {
        bVADSuppressionLogged = true;
        UE_LOG(LogDoubaoRealtime, Log, TEXT("VAD SPEECH SUPPRESSED Reason=TTSActive"));
    }
    if (!bSuppressed)
    {
        bVADSuppressionLogged = false;
    }

    if (Result.bSpeechStarted)
    {
        const bool bBargeIn = Result.bBargeInConfirmed;
        const bool bServerTTSActive = ResponsePlaybackState.IsValid() &&
            ResponsePlaybackState->bServerTTSActive;
        const bool bLocalAudioPlaying = ResponsePlaybackState.IsValid() &&
            ResponsePlaybackState->bLocalAudioPlaying;
        const int32 BufferedPCMBytes = ResponsePlaybackState.IsValid()
            ? ResponsePlaybackState->BufferedPCMBytes : 0;
        const FString InterruptedReplyID = ResponsePlaybackState.IsValid()
            ? ResponsePlaybackState->CurrentReplyID : FString();
        double Event515SendTime = 0.0;
        if (bBargeIn)
        {
            if (bBargeInCommittedForCurrentTurn)
            {
                UE_LOG(LogDoubaoRealtime, Warning,
                    TEXT("VAD BARGE-IN duplicate confirmation ignored SessionID=%s"), *SessionID);
                return;
            }
            bBargeInCommittedForCurrentTurn = true;
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("VAD BARGE-IN CONFIRMED SessionID=%s RMS=%.5f ConfirmedMs=%d ServerTTSActive=%s LocalAudioPlaying=%s BufferedPCMBytes=%d ReplyID=%s PreRollFrames=%d PreRollBytes=%d"),
                *SessionID, Result.Rms, Result.ConfirmedMs,
                bServerTTSActive ? TEXT("true") : TEXT("false"),
                bLocalAudioPlaying ? TEXT("true") : TEXT("false"),
                BufferedPCMBytes,
                InterruptedReplyID.IsEmpty() ? TEXT("<none>") : *InterruptedReplyID,
                Result.PreRollFrames, Result.PreRollPcm.Num());
            InterruptCurrentResponseInternal(true, TEXT("VoiceActivityBargeIn"));
            Event515SendTime = FPlatformTime::Seconds();
        }
        if (!BeginAudioTurn())
        {
            UE_LOG(LogDoubaoRealtime, Warning,
                TEXT("VAD speech start ignored: previous ASR turn is not Idle"));
            bBargeInCommittedForCurrentTurn = false;
            BargeInCandidateStartTime = 0.0;
            MicrophoneCapture->SetAudioUploadEnabled(false);
            VoiceActivityDetector->StartListening();
            return;
        }
        MicrophoneCapture->SetAudioUploadEnabled(true);
        const uint64 TurnID = PTTTurnController->GetTurnID();
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("VAD SPEECH START Turn=%llu RMS=%.5f ConfirmedMs=%d PreRollMs=%d PreRollFrames=%d PreRollBytes=%d"),
            TurnID, Result.Rms, Result.ConfirmedMs, RuntimePreRollMs,
            Result.PreRollFrames, Result.PreRollPcm.Num());
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("VOICE ACTIVITY TURN START Turn=%llu SessionID=%s"), TurnID, *SessionID);
        int32 UploadedFrames = 0;
        double FirstAudioSendTime = 0.0;
        for (int32 Offset = 0; Offset + FDoubaoVoiceActivityDetector::BytesPerFrame <= Result.PreRollPcm.Num();
            Offset += FDoubaoVoiceActivityDetector::BytesPerFrame)
        {
            const TConstArrayView<uint8> Frame(Result.PreRollPcm.GetData() + Offset,
                FDoubaoVoiceActivityDetector::BytesPerFrame);
            if (PTTDiagnostics.IsValid())
            {
                PTTDiagnostics->AnalyzePcm16Le(Frame, Now);
            }
            if (SendAudioEvent(Frame) && FirstAudioSendTime <= 0.0)
            {
                FirstAudioSendTime = FPlatformTime::Seconds();
            }
            ++UploadedFrames;
        }
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("VAD PREROLL Turn=%llu PreRollFramesStored=%d PreRollFramesUploaded=%d PreRollBytesUploaded=%d"),
            TurnID, Result.PreRollFrames, UploadedFrames,
            UploadedFrames * FDoubaoVoiceActivityDetector::BytesPerFrame);
        if (bBargeIn)
        {
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("VOICE ACTIVITY BARGE-IN TURN START Turn=%llu SessionID=%s PreRollFramesUploaded=%d PreRollBytesUploaded=%d"),
                TurnID, *SessionID, UploadedFrames,
                UploadedFrames * FDoubaoVoiceActivityDetector::BytesPerFrame);
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("VAD BARGE-IN LATENCY Turn=%llu BargeInDetectMs=%.2f BargeInConfirmTo515Ms=%.2f BargeIn515ToFirstAudioMs=%.2f"),
                TurnID,
                BargeInCandidateStartTime > 0.0 ? (Now - BargeInCandidateStartTime) * 1000.0 : 0.0,
                Event515SendTime > 0.0 ? (Event515SendTime - Now) * 1000.0 : 0.0,
                FirstAudioSendTime > 0.0 && Event515SendTime > 0.0
                    ? (FirstAudioSendTime - Event515SendTime) * 1000.0 : 0.0);
        }
        BargeInCandidateStartTime = 0.0;
        return;
    }

    if (Result.bUploadCurrentFrame && MicrophoneCapture.IsValid() &&
        MicrophoneCapture->IsAudioUploadEnabled())
    {
        if (PTTDiagnostics.IsValid())
        {
            PTTDiagnostics->AnalyzePcm16Le(Packet, Now);
        }
        SendAudioEvent(Packet);
    }
    if (Result.bSpeechEnded)
    {
        const double TurnRms = VoiceActivityDetector->GetTurnSampleCount() > 0
            ? FMath::Sqrt(VoiceActivityDetector->GetTurnSquareSum() /
                static_cast<double>(VoiceActivityDetector->GetTurnSampleCount()))
            : 0.0;
        const double ActiveRatio = VoiceActivityDetector->GetSpeechFrameCount() > 0
            ? static_cast<double>(VoiceActivityDetector->GetActiveSpeechFrameCount()) /
                VoiceActivityDetector->GetSpeechFrameCount()
            : 0.0;
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("VAD SPEECH END Turn=%llu SpeechDuration=%dms TrailingSilenceMs=%d Peak=%.5f RMS=%.5f ActiveRatio=%.3f MinSpeechMs=%d"),
            PTTTurnController.IsValid() ? PTTTurnController->GetTurnID() : 0,
            Result.SpeechDurationMs, Result.TrailingSilenceMs,
            VoiceActivityDetector->GetTurnPeak(), TurnRms, ActiveRatio,
            RuntimeMinSpeechDurationMs);
        FinalizeVoiceActivityTurn();
    }
}

void UDoubaoRealtimeSubsystem::FinalizeVoiceActivityTurn()
{
    if (!IsVoiceActivityMode() || !PTTTurnController.IsValid() ||
        !PTTTurnController->IsCapturingOrStopPending())
    {
        return;
    }
    const uint64 TurnID = PTTTurnController->GetTurnID();
    const double CaptureStartTime = PTTTurnController->GetStartTime();
    const bool bEndASRSent = StopAudioInput(true, true);
    if (bEndASRSent)
    {
        const double EndASRSentTime = FPlatformTime::Seconds();
        PTTTurnController->MarkAwaitingASRCompletion(EndASRSentTime);
        if (VoiceActivityDetector.IsValid())
        {
            VoiceActivityDetector->MarkAwaitingASRCompletion();
        }
        StartPTTWatchdog();
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("VOICE ACTIVITY ENDASR Turn=%llu Event400Seq=%llu CaptureDuration=%.2fs State=AwaitingASRCompletion Capture=true Upload=false"),
            TurnID, PTTDiagnostics.IsValid() ? PTTDiagnostics->Event400TxSequence : 0,
            EndASRSentTime - CaptureStartTime);
    }
    else
    {
        UE_LOG(LogDoubaoRealtime, Warning,
            TEXT("VOICE ACTIVITY EndASR failed Turn=%llu"), TurnID);
        ResetPTTTurnState();
        if (VoiceActivityDetector.IsValid())
        {
            VoiceActivityDetector->StartListening();
        }
    }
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
    ProcessNoContentResetBarrier();
    return true;
}

void UDoubaoRealtimeSubsystem::FinalizeStopTalking()
{
    if (RuntimeInputMode != EDoubaoInputMode::PushToTalk || !PTTTurnController.IsValid() ||
        !PTTTurnController->IsCapturingOrStopPending())
    {
        return;
    }

    const uint64 TurnID = PTTTurnController->GetTurnID();
    const double CaptureStartTime = PTTTurnController->GetStartTime();
    const bool bEndASRSent = StopAudioInput(true);
    if (bEndASRSent)
    {
        const double EndASRSentTime = FPlatformTime::Seconds();
        PTTTurnController->MarkAwaitingASRCompletion(EndASRSentTime);
        StartPTTWatchdog();
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("EndASR Sent Event=400 Turn=%llu CaptureDuration=%.2fs State=%s"),
            TurnID,
            EndASRSentTime - CaptureStartTime,
            DoubaoPTTTurnStateToString(PTTTurnController->GetState()));
    }
    else
    {
        UE_LOG(LogDoubaoRealtime, Warning,
            TEXT("EndASR was not sent; resetting PTT Turn=%llu"), TurnID);
        ResetPTTTurnState();
    }
}

bool UDoubaoRealtimeSubsystem::HandlePTTWatchdog(float DeltaTime)
{
    if (!PTTTurnController.IsValid() || !PTTTurnController->IsAwaitingASRCompletion())
    {
        PTTWatchdogHandle.Reset();
        return false;
    }

    if (bPTTWatchdogReported)
    {
        return true;
    }

    const UDoubaoRealtimeSettings* Settings = GetDefault<UDoubaoRealtimeSettings>();
    const double TimeoutSeconds = FMath::Clamp(
        static_cast<double>(Settings->ASRCompletionWatchdogSeconds), 1.0, 60.0);
    const double WaitingSeconds = FPlatformTime::Seconds() - PTTTurnController->GetEndASRSentTime();
    if (WaitingSeconds >= TimeoutSeconds)
    {
        bPTTWatchdogReported = true;
        if (PTTDiagnostics.IsValid())
        {
            PTTDiagnostics->MarkASRTimeout();
        }
        UE_LOG(LogDoubaoRealtime, Error,
            TEXT("ASR TURN TIMEOUT Turn=%llu Waiting=%.1fs CurrentSessionID=%s LastRawServerEvent=%d LastRawServerEventAge=%.1fs LastRawServerSessionID=%s WebSocketConnected=%s SessionActive=%s RecoveryStarting=true"),
            PTTTurnController->GetTurnID(),
            WaitingSeconds,
            SessionID.IsEmpty() ? TEXT("<none>") : *SessionID,
            LastRawServerEvent,
            LastRawServerEventTime > 0.0 ? FPlatformTime::Seconds() - LastRawServerEventTime : -1.0,
            LastRawServerSessionID.IsEmpty() ? TEXT("<none>") : *LastRawServerSessionID,
            IsConnected() ? TEXT("true") : TEXT("false"),
            IsSessionActive() ? TEXT("true") : TEXT("false"));
        LogASRTimeoutDiagnostics();
        LogPTTASREventSummary();
        BeginASRTimeoutRecovery();
    }
    return true;
}

void UDoubaoRealtimeSubsystem::StartPTTWatchdog()
{
    StopPTTWatchdog();
    bPTTWatchdogReported = false;
    PTTWatchdogHandle = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateUObject(this, &UDoubaoRealtimeSubsystem::HandlePTTWatchdog), 1.0f);
}

void UDoubaoRealtimeSubsystem::StopPTTWatchdog()
{
    if (PTTWatchdogHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(PTTWatchdogHandle);
        PTTWatchdogHandle.Reset();
    }
    bPTTWatchdogReported = false;
}

void UDoubaoRealtimeSubsystem::ResetPTTTurnState()
{
    StopPTTWatchdog();
    if (PTTTurnController.IsValid())
    {
        PTTTurnController->Reset();
    }
    if (NoContentReset.IsValid())
    {
        NoContentReset->Reset();
    }
}

bool UDoubaoRealtimeSubsystem::SendNoContentResetInterrupt(uint64 TurnID)
{
    if (!NoContentReset.IsValid() || SessionID.IsEmpty() || !IsSessionActive())
    {
        UE_LOG(LogDoubaoRealtime, Warning,
            TEXT("NO_CONTENT RESET SEND FAILED Turn=%llu SessionID=%s WebSocketConnected=%s"),
            TurnID,
            SessionID.IsEmpty() ? TEXT("<none>") : *SessionID,
            WebSocketClient.IsValid() && WebSocketClient->IsConnected() ? TEXT("true") : TEXT("false"));
        if (NoContentReset.IsValid())
        {
            NoContentReset->MarkSendFailed();
        }
        return false;
    }

    uint64 TxSequence = 0;
    if (!SendJsonEvent(DoubaoEvent::ClientInterrupt, TEXT("{}"), SessionID, &TxSequence))
    {
        NoContentReset->MarkSendFailed();
        UE_LOG(LogDoubaoRealtime, Warning,
            TEXT("NO_CONTENT RESET SEND FAILED Turn=%llu SessionID=%s WebSocketConnected=%s"),
            TurnID, *SessionID,
            WebSocketClient.IsValid() && WebSocketClient->IsConnected() ? TEXT("true") : TEXT("false"));
        return false;
    }

    const double Now = FPlatformTime::Seconds();
    NoContentReset->MarkSendSucceeded(TurnID, TxSequence, Now);
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("NO_CONTENT RESET START Turn=%llu SessionID=%s Event515TxSeq=%llu BarrierMs=100"),
        TurnID, *SessionID, TxSequence);
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("TX NO_CONTENT RESET Turn=%llu Seq=%llu Event=515 Payload={} PayloadBytes=2 SessionID=%s ThreadId=%u GameThread=%s"),
        TurnID, TxSequence, *SessionID, FPlatformTLS::GetCurrentThreadId(),
        IsInGameThread() ? TEXT("true") : TEXT("false"));
    UE_LOG(LogDoubaoRealtime, Log, TEXT("NO_CONTENT RESET BARRIER DurationMs=100"));
    return true;
}

void UDoubaoRealtimeSubsystem::ProcessNoContentResetBarrier()
{
    if (!NoContentReset.IsValid() || !NoContentReset->IsBarrierActive())
    {
        return;
    }

    const double Now = FPlatformTime::Seconds();
    if (!NoContentReset->CompleteBarrierIfReady(Now))
    {
        return;
    }

    const double ElapsedMilliseconds = (Now - NoContentReset->GetBarrierStartTime()) * 1000.0;
    const uint64 PreviousTurn = NoContentReset->GetSourceTurnID();
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("NO_CONTENT RESET READY PreviousTurn=%llu SessionID=%s ElapsedMs=%.1f"),
        PreviousTurn, SessionID.IsEmpty() ? TEXT("<none>") : *SessionID, ElapsedMilliseconds);
    if (NoContentReset->ConsumeDeferredStart())
    {
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("PTT DEFERRED START EXECUTED PreviousTurn=%llu SessionID=%s"),
            PreviousTurn, SessionID.IsEmpty() ? TEXT("<none>") : *SessionID);
        StartTalking();
    }
}

void UDoubaoRealtimeSubsystem::BeginASRTimeoutRecovery()
{
    RequestSessionRefresh(EDoubaoSessionRecoveryReason::ASRTimeout);
}

void UDoubaoRealtimeSubsystem::RequestSessionRefresh(EDoubaoSessionRecoveryReason Reason)
{
    if (RecoveryState != EDoubaoSessionRecoveryState::None || !IsSessionActive())
    {
        return;
    }

    const UDoubaoRealtimeSettings* Settings = GetDefault<UDoubaoRealtimeSettings>();
    const int32 MaxAttempts = FMath::Clamp(Settings->MaxAutomaticRecoveryAttempts, 1, 2);
    if (MaxAttempts <= 0)
    {
        FailRecovery(TEXT("Automatic recovery is disabled"));
        return;
    }

    RecoveryState = EDoubaoSessionRecoveryState::SessionGrace;
    RecoveryReason = Reason;
    RecoveryOldSessionID = SessionID;
    RecoveryNewSessionID.Reset();
    RecoveryFailureReason.Reset();
    RecoveryStartTime = FPlatformTime::Seconds();
    const double WaitSeconds = Reason == EDoubaoSessionRecoveryReason::FirstNoContent
        ? FMath::Clamp(static_cast<double>(Settings->SessionRecoveryTimeoutSeconds), 3.0, 30.0)
        : FMath::Clamp(static_cast<double>(Settings->SessionRecoveryGraceTimeoutSeconds), 0.5, 5.0);
    RecoveryDeadline = RecoveryStartTime + WaitSeconds;
    AutomaticRecoveryAttempts = 1;
    if (!RecoveryOldSessionID.IsEmpty() && Reason != EDoubaoSessionRecoveryReason::FirstNoContent)
    {
        RetiredSessionIDs.Add(RecoveryOldSessionID);
    }

    UE_LOG(LogDoubaoRealtime, Warning,
        TEXT("SESSION REFRESH START Reason=%s OldSessionID=%s WaitForSessionFinished=%s Timeout=%.2fs"),
        DoubaoSessionRecoveryReasonToString(Reason),
        RecoveryOldSessionID.IsEmpty() ? TEXT("<none>") : *RecoveryOldSessionID,
        Reason == EDoubaoSessionRecoveryReason::FirstNoContent ? TEXT("true") : TEXT("false"),
        WaitSeconds);
    OnSessionRecovering.Broadcast();

    ShutdownSessionAudio();
    if (WebSocketClient.IsValid() && WebSocketClient->IsConnected() && !RecoveryOldSessionID.IsEmpty())
    {
        uint64 TxSequence = 0;
        if (SendJsonEvent(DoubaoEvent::FinishSession, TEXT("{}"), RecoveryOldSessionID, &TxSequence))
        {
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("FINISH SESSION SENT Reason=%s OldSessionID=%s TxSeq=%llu"),
                DoubaoSessionRecoveryReasonToString(Reason), *RecoveryOldSessionID, TxSequence);
        }
    }
    SetState(EDoubaoRealtimeState::SessionFinishing);
    StartRecoveryTicker();
}

void UDoubaoRealtimeSubsystem::BeginSessionRecovery()
{
    if (RecoveryState != EDoubaoSessionRecoveryState::SessionGrace)
    {
        return;
    }

    const UDoubaoRealtimeSettings* Settings = GetDefault<UDoubaoRealtimeSettings>();
    if (!WebSocketClient.IsValid() || !WebSocketClient->IsConnected())
    {
        BeginWebSocketRecovery(TEXT("WebSocket unavailable during Session Recovery"));
        return;
    }

    SessionID.Reset();
    DialogID.Reset();
    SetState(EDoubaoRealtimeState::ConnectionStarted);
    RecoveryState = EDoubaoSessionRecoveryState::RecoveringSession;
    RecoveryDeadline = FPlatformTime::Seconds() + FMath::Clamp(
        static_cast<double>(Settings->SessionRecoveryTimeoutSeconds), 3.0, 30.0);
    StartSession();
    RecoveryNewSessionID = SessionID;
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("SESSION REFRESH STARTSESSION Reason=%s OldSessionID=%s NewSessionID=%s"),
        DoubaoSessionRecoveryReasonToString(RecoveryReason),
        RecoveryOldSessionID.IsEmpty() ? TEXT("<none>") : *RecoveryOldSessionID,
        RecoveryNewSessionID.IsEmpty() ? TEXT("<none>") : *RecoveryNewSessionID);
}

void UDoubaoRealtimeSubsystem::BeginWebSocketRecovery(const FString& Reason)
{
    const UDoubaoRealtimeSettings* Settings = GetDefault<UDoubaoRealtimeSettings>();
    const int32 MaxAttempts = FMath::Clamp(Settings->MaxAutomaticRecoveryAttempts, 1, 2);
    if (AutomaticRecoveryAttempts >= MaxAttempts)
    {
        FailRecovery(Reason);
        return;
    }

    ++AutomaticRecoveryAttempts;
    RecoveryState = EDoubaoSessionRecoveryState::RecoveringConnection;
    RecoveryFailureReason = Reason;
    RecoveryNewSessionID.Reset();
    RecoveryDeadline = FPlatformTime::Seconds() + FMath::Clamp(
        static_cast<double>(Settings->SessionRecoveryTimeoutSeconds), 3.0, 30.0);
    if (!SessionID.IsEmpty())
    {
        RetiredSessionIDs.Add(SessionID);
    }

    UE_LOG(LogDoubaoRealtime, Warning,
        TEXT("SESSION RECOVERY ESCALATE RecoveringConnection Attempt=%d/%d Reason=%s OldSessionID=%s"),
        AutomaticRecoveryAttempts,
        MaxAttempts,
        *Reason,
        RecoveryOldSessionID.IsEmpty() ? TEXT("<none>") : *RecoveryOldSessionID);

    ShutdownSessionAudio();
    SessionID.Reset();
    DialogID.Reset();
    bDisconnectRequested = false;
    if (WebSocketClient.IsValid())
    {
        WebSocketClient->Disconnect();
    }
    SetState(EDoubaoRealtimeState::Disconnected);
    ConnectInternal();
    StartRecoveryTicker();
}

bool UDoubaoRealtimeSubsystem::HandleRecoveryTicker(float DeltaTime)
{
    if (RecoveryState == EDoubaoSessionRecoveryState::None ||
        RecoveryState == EDoubaoSessionRecoveryState::Failed)
    {
        RecoveryTickerHandle.Reset();
        return false;
    }

    if (FPlatformTime::Seconds() < RecoveryDeadline)
    {
        return true;
    }

    switch (RecoveryState)
    {
    case EDoubaoSessionRecoveryState::SessionGrace:
        if (RecoveryReason == EDoubaoSessionRecoveryReason::FirstNoContent)
        {
            BeginWebSocketRecovery(TEXT("SessionFinished event timeout during FirstNoContent refresh"));
        }
        else
        {
            BeginSessionRecovery();
        }
        break;
    case EDoubaoSessionRecoveryState::RecoveringSession:
        BeginWebSocketRecovery(TEXT("New SessionStarted event timeout"));
        break;
    case EDoubaoSessionRecoveryState::RecoveringConnection:
        FailRecovery(TEXT("WebSocket recovery timeout"));
        break;
    default:
        break;
    }
    return RecoveryState != EDoubaoSessionRecoveryState::None &&
        RecoveryState != EDoubaoSessionRecoveryState::Failed;
}

void UDoubaoRealtimeSubsystem::StartRecoveryTicker()
{
    if (!RecoveryTickerHandle.IsValid())
    {
        RecoveryTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
            FTickerDelegate::CreateUObject(this, &UDoubaoRealtimeSubsystem::HandleRecoveryTicker), 0.25f);
    }
}

void UDoubaoRealtimeSubsystem::StopRecoveryTicker()
{
    if (RecoveryTickerHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(RecoveryTickerHandle);
        RecoveryTickerHandle.Reset();
    }
}

void UDoubaoRealtimeSubsystem::FailRecovery(const FString& Reason)
{
    RecoveryState = EDoubaoSessionRecoveryState::Failed;
    RecoveryFailureReason = Reason;
    StopRecoveryTicker();
    ResetPTTTurnState();
    ShutdownSessionAudio();
    ResetLocalSessionPause(true);
    SessionID.Reset();
    DialogID.Reset();
    SetState(EDoubaoRealtimeState::Error);
    UE_LOG(LogDoubaoRealtime, Error,
        TEXT("DOUBAO RECOVERY FAILED OldSessionID=%s Reason=%s WebSocketConnected=%s LastServerEvent=%d"),
        RecoveryOldSessionID.IsEmpty() ? TEXT("<none>") : *RecoveryOldSessionID,
        *Reason,
        WebSocketClient.IsValid() && WebSocketClient->IsConnected() ? TEXT("true") : TEXT("false"),
        LastRawServerEvent);
    ReportError(DoubaoEvent::ASREnded, 0, Reason, false);
    OnSessionRecoveryFailed.Broadcast();
}

void UDoubaoRealtimeSubsystem::CompleteSessionRecovery(const FString& IncomingSessionID)
{
    const double RecoveryDuration = FPlatformTime::Seconds() - RecoveryStartTime;
    const FString OldSessionID = RecoveryOldSessionID;
    const EDoubaoSessionRecoveryReason CompletedReason = RecoveryReason;
    StopRecoveryTicker();
    RecoveryState = EDoubaoSessionRecoveryState::None;
    RecoveryReason = EDoubaoSessionRecoveryReason::None;
    AutomaticRecoveryAttempts = 0;
    RecoveryFailureReason.Reset();
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("SESSION REFRESH SUCCESS Reason=%s OldSessionID=%s NewSessionID=%s DurationMs=%.1f WebSocketReused=%s"),
        DoubaoSessionRecoveryReasonToString(CompletedReason),
        OldSessionID.IsEmpty() ? TEXT("<none>") : *OldSessionID,
        IncomingSessionID.IsEmpty() ? TEXT("<none>") : *IncomingSessionID,
        RecoveryDuration * 1000.0,
        WebSocketClient.IsValid() && WebSocketClient->IsConnected() ? TEXT("true") : TEXT("false"));
    OnSessionRecovered.Broadcast();
    if (CompletedReason == EDoubaoSessionRecoveryReason::FirstNoContent &&
        NoContentRecovery.IsValid() && NoContentRecovery->ConsumeDeferredPTTStart())
    {
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("PTT DEFERRED START EXECUTED Reason=SessionRefresh SessionID=%s"),
            IncomingSessionID.IsEmpty() ? TEXT("<none>") : *IncomingSessionID);
        StartTalking();
    }
}

void UDoubaoRealtimeSubsystem::InterruptCurrentResponseInternal(
    bool bSendClientInterrupt,
    const TCHAR* Reason)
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
            TEXT("TTS CLIENT INTERRUPT Event=515 Sent Reason=%s ReplyID=%s SessionID=%s"),
            Reason,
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

void UDoubaoRealtimeSubsystem::SetLocalInputControlMode(EDoubaoLocalInputControlMode Value)
{
    if (IsSessionActive())
    {
        UE_LOG(LogDoubaoRealtime, Warning,
            TEXT("SetLocalInputControlMode ignored while Session is active; configure before StartSession"));
        return;
    }
    RuntimeLocalInputControlMode = Value;
}

void UDoubaoRealtimeSubsystem::SetVoiceActivityParameters(
    float StartRmsThreshold,
    float EndRmsThreshold,
    int32 StartConfirmMs,
    int32 EndSilenceMs,
    int32 InPreRollMs,
    int32 InMinSpeechDurationMs)
{
    RuntimeSpeechStartRmsThreshold = StartRmsThreshold;
    RuntimeSpeechEndRmsThreshold = EndRmsThreshold;
    RuntimeSpeechStartConfirmMs = StartConfirmMs;
    RuntimeSpeechEndSilenceMs = EndSilenceMs;
    RuntimePreRollMs = InPreRollMs;
    RuntimeMinSpeechDurationMs = InMinSpeechDurationMs;
    ConfigureVoiceActivityDetector();
}

void UDoubaoRealtimeSubsystem::SetVoiceBargeInParameters(
    bool bEnabled,
    float StartRmsThreshold,
    int32 ConfirmMs)
{
    bRuntimeEnableVoiceBargeIn = bEnabled;
    RuntimeBargeInStartRmsThreshold = FMath::Clamp(StartRmsThreshold, 0.005f, 0.1f);
    RuntimeBargeInConfirmMs = FMath::Clamp(ConfirmMs, 100, 600);
    ConfigureVoiceActivityDetector();
}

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
    UE_LOG(LogDoubaoRealtime, Error,
        TEXT("WEBSOCKET CONNECTION ERROR CONTEXT Timestamp=%.6f SessionID=%s Turn=%llu PTTState=%s LastOutboundSeq=%llu LastInboundFrameSeq=%llu"),
        FPlatformTime::Seconds(),
        SessionID.IsEmpty() ? TEXT("<none>") : *SessionID,
        PTTTurnController.IsValid() ? PTTTurnController->GetTurnID() : 0,
        PTTTurnController.IsValid() ? DoubaoPTTTurnStateToString(PTTTurnController->GetState()) : TEXT("<none>"),
        OutboundSequence.IsValid() ? OutboundSequence->Value : 0,
        InboundTransportDiagnostics.IsValid() ? InboundTransportDiagnostics->InboundWebSocketFrameSequence : 0);
    ClearPendingChatResponses();
    ClearASRState();
    ResetPTTTurnState();
    if (RecoveryState == EDoubaoSessionRecoveryState::RecoveringConnection)
    {
        UE_LOG(LogDoubaoRealtime, Verbose,
            TEXT("Ignoring expected WebSocket error during active recovery reconnect: %s"), *Message);
        return;
    }
    if (RecoveryState != EDoubaoSessionRecoveryState::None &&
        RecoveryState != EDoubaoSessionRecoveryState::Failed)
    {
        BeginWebSocketRecovery(FString::Printf(TEXT("WebSocket error during recovery: %s"), *Message));
        return;
    }
    if (!bDisconnectRequested && !SessionID.IsEmpty())
    {
        bRestoreSessionAfterReconnect = true;
    }
    ReportError(0, 0, Message);
    ScheduleReconnect();
}

void UDoubaoRealtimeSubsystem::HandleWebSocketClosed(int32 StatusCode, const FString& Reason, bool bWasClean)
{
    const bool bRemoteExpiration = FDoubaoReconnectPolicy::IsRemoteConnectionExpiration(
        StatusCode, Reason, bDisconnectRequested);
    const bool bShouldReconnect = FDoubaoReconnectPolicy::ShouldReconnectAfterClose(
        StatusCode, Reason, bWasClean, bDisconnectRequested);
    const bool bHadSession = !SessionID.IsEmpty();
    ClearPendingChatResponses();
    ClearASRState();
    ResetPTTTurnState();
    if (RecoveryState == EDoubaoSessionRecoveryState::RecoveringConnection)
    {
        UE_LOG(LogDoubaoRealtime, Verbose,
            TEXT("Ignoring expected WebSocket close during active recovery reconnect Status=%d Reason=%s"),
            StatusCode, *Reason);
        return;
    }
    if (RecoveryState != EDoubaoSessionRecoveryState::None &&
        RecoveryState != EDoubaoSessionRecoveryState::Failed)
    {
        BeginWebSocketRecovery(FString::Printf(TEXT("WebSocket closed during recovery: %s"), *Reason));
        return;
    }
    if (bShouldReconnect && bHadSession)
    {
        bRestoreSessionAfterReconnect = true;
    }
    if (bRemoteExpiration)
    {
        UE_LOG(LogDoubaoRealtime, Warning,
            TEXT("WEBSOCKET REMOTE EXPIRATION DETECTED Code=%d Clean=%s Reason=%s ClientRequestedClose=%s ReconnectAttempt=%d SessionID=%s LocalSessionPaused=%s State=%s"),
            StatusCode,
            bWasClean ? TEXT("true") : TEXT("false"),
            *Reason,
            bDisconnectRequested ? TEXT("true") : TEXT("false"),
            ReconnectHandle.IsValid() ? ReconnectAttempts : ReconnectAttempts + 1,
            SessionID.IsEmpty() ? TEXT("<none>") : *SessionID,
            IsSessionPaused() ? TEXT("true") : TEXT("false"),
            *UEnum::GetValueAsString(State));
    }
    SetState(EDoubaoRealtimeState::Disconnected);
    if (bShouldReconnect)
    {
        if (!bWasClean)
        {
            ReportError(0, StatusCode,
                FString::Printf(TEXT("WebSocket closed unexpectedly: %s"), *Reason), false);
        }
        ScheduleReconnect();
    }
}

void UDoubaoRealtimeSubsystem::ScheduleReconnect()
{
    if (!FDoubaoReconnectPolicy::CanSchedule(bDisconnectRequested, ReconnectHandle.IsValid()))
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

void UDoubaoRealtimeSubsystem::HandleLevelZeroWebSocketFrame(const FDoubaoWebSocketLevelZeroFrame& Frame)
{
    if (InboundTransportDiagnostics.IsValid())
    {
        const uint64 ObservedSequence = InboundTransportDiagnostics->ObserveFrame(
            Frame.FragmentBytes, Frame.FirstHeaderBytes, Frame.Timestamp);
        if (ObservedSequence != Frame.FrameSequence)
        {
            UE_LOG(LogDoubaoRealtime, Warning,
                TEXT("RX WS FRAME SEQUENCE MISMATCH ClientSeq=%llu DiagnosticsSeq=%llu"),
                Frame.FrameSequence, ObservedSequence);
        }
    }

    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("RX WS FRAME FrameSeq=%llu CallbackBytes=%d BytesRemaining=unavailable IsFinalFragment=%s ThreadId=%u GameThread=%s Timestamp=%.6f CurrentSessionID=%s CurrentPTTTurn=%llu CurrentPTTState=%s FirstHeaderBytes=%s"),
        Frame.FrameSequence,
        Frame.FragmentBytes,
        Frame.bIsFinalFragment ? TEXT("true") : TEXT("false"),
        Frame.ThreadID,
        Frame.bGameThread ? TEXT("true") : TEXT("false"),
        Frame.Timestamp,
        SessionID.IsEmpty() ? TEXT("<none>") : *SessionID,
        PTTTurnController.IsValid() ? PTTTurnController->GetTurnID() : 0,
        PTTTurnController.IsValid() ? DoubaoPTTTurnStateToString(PTTTurnController->GetState()) : TEXT("<none>"),
        *Frame.FirstHeaderBytes);

    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("RX WS FRAGMENT MessageAssemblyId=%llu FragmentIndex=%d FragmentBytes=%d BytesRemaining=unavailable IsFinalFragment=%s AccumulatedBytes=%d"),
        Frame.AssemblyID,
        Frame.FragmentIndex,
        Frame.FragmentBytes,
        Frame.bIsFinalFragment ? TEXT("true") : TEXT("false"),
        Frame.AccumulatedBytes);
    if (Frame.bIsFinalFragment)
    {
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("RX WS MESSAGE COMPLETE AssemblyId=%llu Fragments=%d TotalBytes=%d LastFrameSeq=%llu"),
            Frame.AssemblyID, Frame.FragmentIndex, Frame.AccumulatedBytes, Frame.FrameSequence);
    }
}

void UDoubaoRealtimeSubsystem::HandleBinaryMessage(FDoubaoCompletedWebSocketMessage&& Message)
{
    const FString HeaderBytes = FormatHeaderBytes(Message.Bytes);
    const FDoubaoParsedFrame Frame = FDoubaoBinaryProtocol::Parse(Message.Bytes);
    if (InboundTransportDiagnostics.IsValid())
    {
        InboundTransportDiagnostics->ObserveProtocolResult(
            Frame.bValid,
            Frame.Event,
            Message.LastFrameSequence,
            static_cast<uint8>(Frame.MessageType),
            Frame.Payload.Num());
    }
    if (!Frame.bValid)
    {
        UE_LOG(LogDoubaoRealtime, Error,
            TEXT("RX PROTOCOL PARSE FAILURE FrameSeq=%llu AssemblyId=%llu TotalBytes=%d FirstHeaderBytes=%s ParseError=%s ThreadId=%u GameThread=%s"),
            Message.LastFrameSequence,
            Message.AssemblyID,
            Message.Bytes.Num(),
            *HeaderBytes,
            *Frame.ParseError,
            FPlatformTLS::GetCurrentThreadId(),
            IsInGameThread() ? TEXT("true") : TEXT("false"));
        ReportError(Frame.Event, Frame.ErrorCode, FString::Printf(TEXT("Protocol parse failed: %s"), *Frame.ParseError));
        return;
    }

    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("RX PROTOCOL FRAME FrameSeq=%llu ParseSuccess=true MessageType=%u Flags=0x%X Serialization=%u Compression=%u Event=%d SessionID=%s PayloadBytes=%d"),
        Message.LastFrameSequence,
        static_cast<uint8>(Frame.MessageType),
        Frame.MessageFlags,
        static_cast<uint8>(Frame.Serialization),
        static_cast<uint8>(Frame.Compression),
        Frame.Event,
        Frame.SessionID.IsEmpty() ? TEXT("<none>") : *Frame.SessionID,
        Frame.Payload.Num());

    if ((Frame.Event == DoubaoEvent::ASRInfo || Frame.Event == DoubaoEvent::ASRResponse ||
        Frame.Event == DoubaoEvent::ASREnded) && TransportTurnDiagnostics.IsValid() &&
        TransportTurnDiagnostics->FirstASRServerFrameTime <= 0.0)
    {
        TransportTurnDiagnostics->FirstASRServerFrameTime = Message.CompletionTimestamp;
    }

    TraceRawServerEvent(Frame);

    if (Frame.Event == DoubaoEvent::DialogCommonError)
    {
        HandleServerCommonError(Frame);
        if (RecoveryState != EDoubaoSessionRecoveryState::None &&
            RecoveryState != EDoubaoSessionRecoveryState::Failed)
        {
            BeginWebSocketRecovery(TEXT("Server Common Error during recovery"));
        }
        return;
    }

    if (ShouldIgnoreIncomingSessionEvent(Frame))
    {
        return;
    }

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
        if (RecoveryState == EDoubaoSessionRecoveryState::RecoveringConnection)
        {
            if (State == EDoubaoRealtimeState::ConnectionStarted)
            {
                StartSession();
            }
            if (State == EDoubaoRealtimeState::SessionStarting)
            {
                RecoveryState = EDoubaoSessionRecoveryState::RecoveringSession;
                RecoveryNewSessionID = SessionID;
                const UDoubaoRealtimeSettings* Settings = GetDefault<UDoubaoRealtimeSettings>();
                RecoveryDeadline = FPlatformTime::Seconds() + FMath::Clamp(
                    static_cast<double>(Settings->SessionRecoveryTimeoutSeconds), 3.0, 30.0);
                UE_LOG(LogDoubaoRealtime, Log,
                    TEXT("SESSION RECOVERY StartSession Sent after ConnectionStarted NewSessionID=%s"),
                    RecoveryNewSessionID.IsEmpty() ? TEXT("<none>") : *RecoveryNewSessionID);
            }
        }
        else if (bRestoreSessionAfterReconnect && State == EDoubaoRealtimeState::ConnectionStarted)
        {
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("WEBSOCKET RECONNECT RESTORING SESSION PreviousSessionID=%s LocalSessionPaused=%s"),
                SessionID.IsEmpty() ? TEXT("<none>") : *SessionID,
                IsSessionPaused() ? TEXT("true") : TEXT("false"));
            StartSession();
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
            const bool bIsRecoverySession =
                RecoveryState == EDoubaoSessionRecoveryState::RecoveringSession &&
                !RecoveryNewSessionID.IsEmpty() && Frame.SessionID == RecoveryNewSessionID;
            const bool bIsReconnectRestoredSession =
                bRestoreSessionAfterReconnect && RecoveryState == EDoubaoSessionRecoveryState::None;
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
            ClearASRState();
            ResetPTTTurnState();
            if ((bIsRecoverySession || bIsReconnectRestoredSession) && LocalConversationPause.IsValid())
            {
                LocalConversationPause->BeginRecoverySession();
            }
            if (NoContentRecovery.IsValid())
            {
                NoContentRecovery->BeginSession();
            }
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
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("SESSION ASR HISTORY RESET SessionID=%s HasSuccessfulASRTurn=false"), *SessionID);
            if (IsVoiceActivityMode() && !StartVoiceActivityListening())
            {
                UE_LOG(LogDoubaoRealtime, Error,
                    TEXT("VOICE ACTIVITY MODE failed to start microphone SessionID=%s"), *SessionID);
            }
            OnSessionStarted.Broadcast(MakeSessionInfo(ConnectionID, SessionID, DialogID));
            if (bIsRecoverySession)
            {
                CompleteSessionRecovery(SessionID);
            }
            if (bIsReconnectRestoredSession)
            {
                bRestoreSessionAfterReconnect = false;
                UE_LOG(LogDoubaoRealtime, Log,
                    TEXT("WEBSOCKET RECONNECT SESSION RESTORED SessionID=%s LocalSessionPaused=%s"),
                    *SessionID, IsSessionPaused() ? TEXT("true") : TEXT("false"));
            }
        }
        break;
    case DoubaoEvent::SessionFinished:
        {
        const bool bRecoverySessionLifecycle =
            RecoveryState != EDoubaoSessionRecoveryState::None &&
            RecoveryState != EDoubaoSessionRecoveryState::Failed;
        const bool bContinueFirstNoContentRefresh =
            RecoveryState == EDoubaoSessionRecoveryState::SessionGrace &&
            RecoveryReason == EDoubaoSessionRecoveryReason::FirstNoContent &&
            (Frame.SessionID.IsEmpty() || Frame.SessionID == RecoveryOldSessionID);
        ShutdownSessionAudio();
        if (!bRecoverySessionLifecycle)
        {
            ResetLocalSessionPause(true);
        }
        UE_LOG(LogDoubaoRealtime, Log, TEXT("SessionFinished SessionID=%s"),
            Frame.SessionID.IsEmpty() ? *SessionID : *Frame.SessionID);
        OnSessionFinished.Broadcast(MakeSessionInfo(ConnectionID, SessionID, DialogID));
        if (bContinueFirstNoContentRefresh && !RecoveryOldSessionID.IsEmpty())
        {
            RetiredSessionIDs.Add(RecoveryOldSessionID);
        }
        SessionID.Reset();
        DialogID.Reset();
        SetState(EDoubaoRealtimeState::ConnectionStarted);
        if (bContinueFirstNoContentRefresh)
        {
            BeginSessionRecovery();
        }
        }
        break;
    case DoubaoEvent::SessionFailed:
        {
            ClearPendingChatResponses();
            ClearASRState();
            const FString MessageText = Frame.PayloadAsUtf8();
            FDoubaoErrorInfo Error;
            Error.EventID = Frame.Event;
            Error.Message = MessageText;
            Error.State = State;
            Error.SessionID = SessionID;
            OnSessionFailed.Broadcast(Error);
            ReportError(Frame.Event, 0, MessageText);
            if (RecoveryState != EDoubaoSessionRecoveryState::None &&
                RecoveryState != EDoubaoSessionRecoveryState::Failed)
            {
                BeginWebSocketRecovery(TEXT("SessionFailed during recovery"));
            }
            else
            {
                ResetLocalSessionPause(true);
            }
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
                UE_LOG(LogDoubaoRealtime, Log,
                    TEXT("RX Event=550 IGNORED Reason=StaleReply ReplyID=%s"),
                    Result.ReplyID.IsEmpty() ? TEXT("<none>") : *Result.ReplyID);
                break;
            }
            OnChatText.Broadcast(Result);
            AppendChatFragment(Result);
            UE_LOG(LogDoubaoRealtime, Verbose, TEXT("RX Event=550 HANDLED ReplyID=%s"),
                Result.ReplyID.IsEmpty() ? TEXT("<none>") : *Result.ReplyID);
        }
        break;
    case DoubaoEvent::ChatTextQueryConfirmed:
        UE_LOG(LogDoubaoRealtime, Verbose, TEXT("ChatTextQuery confirmed"));
        break;
    case DoubaoEvent::ChatEnded:
        {
            const TSharedPtr<FJsonObject> Payload = FindPayloadObject(ParseJsonObject(Frame.PayloadAsUtf8()));
            const FString QuestionID = GetString(Payload, TEXT("question_id"));
            const FString ReplyID = GetString(Payload, TEXT("reply_id"));
            if (ReplyID.IsEmpty())
            {
                UE_LOG(LogDoubaoRealtime, Warning, TEXT("RX Event=559 IGNORED Reason=MissingReplyID"));
                break;
            }
            if (ChatResponseAggregator && ChatResponseAggregator->IsStale(QuestionID, ReplyID))
            {
                UE_LOG(LogDoubaoRealtime, Log,
                    TEXT("RX Event=559 IGNORED Reason=StaleReply ReplyID=%s"), *ReplyID);
                break;
            }
            CompleteChatResponse(QuestionID, ReplyID);
            UE_LOG(LogDoubaoRealtime, Verbose, TEXT("RX Event=559 HANDLED ReplyID=%s"), *ReplyID);
        }
        break;
    case DoubaoEvent::ASRInfo:
        {
            const TSharedPtr<FJsonObject> Payload = FindPayloadObject(ParseJsonObject(Frame.PayloadAsUtf8()));
            const FString QuestionID = GetString(Payload, TEXT("question_id"));
            if (ASRState.IsValid())
            {
                ASRState->Begin(QuestionID);
            }
            UE_LOG(LogDoubaoRealtime, Log, TEXT("ASR Started QuestionID=%s"),
                QuestionID.IsEmpty() ? TEXT("<none>") : *QuestionID);
        }
        OnASRStarted.Broadcast();
        UE_LOG(LogDoubaoRealtime, Verbose, TEXT("RX Event=450 HANDLED"));
        break;
    case DoubaoEvent::ASRResponse:
        {
            const TSharedPtr<FJsonObject> Payload = FindPayloadObject(ParseJsonObject(Frame.PayloadAsUtf8()));
            if (!TransportTurnDiagnostics.IsValid() || !TransportTurnDiagnostics->bSanitized451Logged)
            {
                UE_LOG(LogDoubaoRealtime, Log, TEXT("SANITIZED ASR JSON Event=451 Payload=%s"),
                    *FDoubaoJsonSanitizer::Sanitize(Frame.PayloadAsUtf8()));
                if (TransportTurnDiagnostics.IsValid())
                {
                    TransportTurnDiagnostics->bSanitized451Logged = true;
                }
            }
            LogASRParsedPayload(Frame.Event, Frame, Payload);
            HandleASRResponse(Payload);
            UE_LOG(LogDoubaoRealtime, Verbose, TEXT("RX Event=451 HANDLED"));
        }
        break;
    case DoubaoEvent::ASREnded:
        {
            const TSharedPtr<FJsonObject> Payload = FindPayloadObject(ParseJsonObject(Frame.PayloadAsUtf8()));
            bool bNoContent = false;
            if (Payload.IsValid())
            {
                Payload->TryGetBoolField(TEXT("no_content"), bNoContent);
            }
            if (!TransportTurnDiagnostics.IsValid() || !TransportTurnDiagnostics->bSanitized459Logged)
            {
                UE_LOG(LogDoubaoRealtime, Log, TEXT("SANITIZED ASR JSON Event=459 Payload=%s"),
                    *FDoubaoJsonSanitizer::Sanitize(Frame.PayloadAsUtf8()));
                if (TransportTurnDiagnostics.IsValid())
                {
                    TransportTurnDiagnostics->bSanitized459Logged = true;
                }
            }
            LogASRParsedPayload(Frame.Event, Frame, Payload);
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("RX Event=459 Guard State Turn=%llu QuestionID=%s Incoming459CountForTurn=%d bCompletedAlready=%s CompletedQuestionID=%s LatestASRTextChars=%d LatestFinalTextChars=%d"),
                PTTDiagnostics.IsValid() ? PTTDiagnostics->TurnID : 0,
                ASRState.IsValid() && !ASRState->CurrentQuestionID.IsEmpty() ? *ASRState->CurrentQuestionID : TEXT("<none>"),
                PTTDiagnostics.IsValid() ? PTTDiagnostics->Event459Count : 0,
                ASRState.IsValid() && ASRState->bCompletionEmitted ? TEXT("true") : TEXT("false"),
                ASRState.IsValid() && ASRState->bCompletionEmitted && !ASRState->CurrentQuestionID.IsEmpty()
                    ? *ASRState->CurrentQuestionID : TEXT("<none>"),
                ASRState.IsValid() ? ASRState->LatestASRText.Len() : 0,
                ASRState.IsValid() ? ASRState->LatestFinalASRText.Len() : 0);
            FDoubaoASRResult Result;
            bool bUsedFinal = false;
            const bool bShouldBroadcast = ASRState.IsValid() && ASRState->Complete(Result, bUsedFinal);
            if (bShouldBroadcast)
            {
                UE_LOG(LogDoubaoRealtime, Log,
                    TEXT("ASR Completed QuestionID=%s Characters=%d UsedFinal=%s"),
                    Result.QuestionID.IsEmpty() ? TEXT("<none>") : *Result.QuestionID,
                    Result.Text.Len(),
                    bUsedFinal ? TEXT("true") : TEXT("false"));
                OnASRCompleted.Broadcast(Result);
                if (PTTDiagnostics.IsValid())
                {
                    PTTDiagnostics->QuestionID = Result.QuestionID;
                    PTTDiagnostics->LatestASRTextChars = Result.Text.Len();
                    PTTDiagnostics->LatestFinalTextChars =
                        ASRState.IsValid() ? ASRState->LatestFinalASRText.Len() : 0;
                    PTTDiagnostics->CompleteASR(Result.Text);
                }
            }
            else
            {
                UE_LOG(LogDoubaoRealtime, Log,
                    TEXT("RX Event=459 IGNORED Reason=DuplicateASREnded Turn=%llu Incoming459Count=%d"),
                    PTTDiagnostics.IsValid() ? PTTDiagnostics->TurnID : 0,
                    PTTDiagnostics.IsValid() ? PTTDiagnostics->Event459Count : 0);
            }
            bool bCurrentTurnCompleted = false;
            uint64 CompletedTurnID = 0;
            if ((RuntimeInputMode == EDoubaoInputMode::PushToTalk || IsVoiceActivityMode()) &&
                PTTTurnController.IsValid() &&
                PTTTurnController->IsAwaitingASRCompletion())
            {
                const uint64 TurnID = PTTTurnController->GetTurnID();
                CompletedTurnID = TurnID;
                const double CaptureDuration =
                    PTTTurnController->GetEndASRSentTime() - PTTTurnController->GetStartTime();
                const double EndASRSentTime = PTTTurnController->GetEndASRSentTime();
                const bool bCompleted = PTTTurnController->CompleteASR();
                bCurrentTurnCompleted = bCompleted;
                if (TransportTurnDiagnostics.IsValid())
                {
                    TransportTurnDiagnostics->MarkASRCompletion(
                        InboundTransportDiagnostics.IsValid()
                            ? InboundTransportDiagnostics->InboundWebSocketFrameSequence
                            : 0,
                        FPlatformTime::Seconds());
                }
                StopPTTWatchdog();
                const double CompletionLatency =
                    EndASRSentTime > 0.0
                        ? FPlatformTime::Seconds() - EndASRSentTime
                        : 0.0;
                if (bCompleted)
                {
                    UE_LOG(LogDoubaoRealtime, Log,
                    TEXT("ASR Turn Completed Turn=%llu CaptureDuration=%.2fs CompletionLatency=%.2fs State=%s"),
                    TurnID,
                    CaptureDuration,
                    CompletionLatency,
                    DoubaoPTTTurnStateToString(PTTTurnController->GetState()));
                    if (IsVoiceActivityMode() && VoiceActivityDetector.IsValid() && IsSessionActive())
                    {
                        bBargeInCommittedForCurrentTurn = false;
                        BargeInCandidateStartTime = 0.0;
                        VoiceActivityDetector->CompleteASR();
                        if (!IsSessionPaused())
                        {
                            UE_LOG(LogDoubaoRealtime, Log,
                                TEXT("VAD LISTENING Turn=%llu SessionID=%s Capture=true Upload=false"),
                                TurnID, *SessionID);
                        }
                    }
                    if (IsSessionPaused() && LocalConversationPause.IsValid())
                    {
                        LocalConversationPause->CompleteTurn();
                        LogLocalSessionPaused(TEXT("ActiveTurnCompleted"));
                    }
                }
            }
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("RX ASREnded Turn=%llu NoContent=%s CurrentTurnCompleted=%s"),
                CompletedTurnID,
                bNoContent ? TEXT("true") : TEXT("false"),
                bCurrentTurnCompleted ? TEXT("true") : TEXT("false"));
            const bool bCurrentFirstCompletion = bShouldBroadcast && bCurrentTurnCompleted;
            if (NoContentRecovery.IsValid() && bCurrentFirstCompletion &&
                NoContentRecovery->MarkSuccessfulASRTurn(CompletedTurnID, bNoContent, Result.Text))
            {
                UE_LOG(LogDoubaoRealtime, Log,
                    TEXT("SESSION ASR SUCCESS MARK Turn=%llu SessionID=%s HasSuccessfulASRTurn=true"),
                    CompletedTurnID, SessionID.IsEmpty() ? TEXT("<none>") : *SessionID);
            }
            const EDoubaoNoContentRecoveryStrategy RecoveryStrategy = NoContentRecovery.IsValid()
                ? NoContentRecovery->ObserveNoContent(
                    CompletedTurnID, bNoContent, bCurrentFirstCompletion)
                : EDoubaoNoContentRecoveryStrategy::None;
            if (RecoveryStrategy != EDoubaoNoContentRecoveryStrategy::None)
            {
                UE_LOG(LogDoubaoRealtime, Log,
                    TEXT("NO_CONTENT RECOVERY Turn=%llu Strategy=%s HasSuccessfulASRTurn=%s SessionID=%s"),
                    CompletedTurnID,
                    DoubaoNoContentRecoveryStrategyToString(RecoveryStrategy),
                    NoContentRecovery->HasSuccessfulASRTurnInCurrentSession() ? TEXT("true") : TEXT("false"),
                    SessionID.IsEmpty() ? TEXT("<none>") : *SessionID);
            }
            if (RecoveryStrategy == EDoubaoNoContentRecoveryStrategy::Event515 &&
                NoContentReset.IsValid() && NoContentReset->ObserveCompletion(
                    CompletedTurnID, true, bCurrentFirstCompletion))
            {
                UE_LOG(LogDoubaoRealtime, Log,
                    TEXT("NO_CONTENT RESET START Strategy=Event515 HasSuccessfulASRTurn=true Turn=%llu"),
                    CompletedTurnID);
                SendNoContentResetInterrupt(CompletedTurnID);
            }
            else if (RecoveryStrategy == EDoubaoNoContentRecoveryStrategy::SessionRefresh)
            {
                UE_LOG(LogDoubaoRealtime, Warning,
                    TEXT("FIRST NO_CONTENT DETECTED Turn=%llu SessionID=%s HasSuccessfulASRTurn=false"),
                    CompletedTurnID, SessionID.IsEmpty() ? TEXT("<none>") : *SessionID);
                RequestSessionRefresh(EDoubaoSessionRecoveryReason::FirstNoContent);
            }
            if (bShouldBroadcast && Result.Text.IsEmpty())
            {
                UE_LOG(LogDoubaoRealtime, Warning,
                    TEXT("EMPTY ASR TURN Turn=%llu CaptureDuration=%.2fs Peak=%.4f RMS=%.4f MeanAbs=%.4f ActiveRatio=%.3f Event450=%d Event451=%d Event459=%d QuestionID=%s Outcome=EmptyASR"),
                    PTTDiagnostics.IsValid() ? PTTDiagnostics->TurnID : 0,
                    PTTDiagnostics.IsValid() ? PTTDiagnostics->FinalStopTime - PTTDiagnostics->StartTime : 0.0,
                    PTTDiagnostics.IsValid() ? PTTDiagnostics->PeakAmplitude : 0.0,
                    PTTDiagnostics.IsValid() ? PTTDiagnostics->GetRmsAmplitude() : 0.0,
                    PTTDiagnostics.IsValid() ? PTTDiagnostics->GetMeanAbsoluteAmplitude() : 0.0,
                    PTTDiagnostics.IsValid() ? PTTDiagnostics->GetActiveRatio() : 0.0,
                    PTTDiagnostics.IsValid() ? PTTDiagnostics->Event450Count : 0,
                    PTTDiagnostics.IsValid() ? PTTDiagnostics->Event451Count : 0,
                    PTTDiagnostics.IsValid() ? PTTDiagnostics->Event459Count : 0,
                    Result.QuestionID.IsEmpty() ? TEXT("<none>") : *Result.QuestionID);
            }
            if (bShouldBroadcast)
            {
                LogPTTASREventSummary();
            }
            if (bShouldBroadcast)
            {
                UE_LOG(LogDoubaoRealtime, Verbose, TEXT("RX Event=459 HANDLED"));
            }
        }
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
            const FString QuestionID = GetString(Payload, TEXT("question_id"));
            const FString ReplyID = GetString(Payload, TEXT("reply_id"));
            if (ResponsePlaybackState.IsValid() &&
                !ResponsePlaybackState->ShouldAcceptControlEvent(QuestionID, ReplyID))
            {
                UE_LOG(LogDoubaoRealtime, Log,
                    TEXT("TTS LATE PACKET DROPPED Reason=InterruptedReply ReplyID=%s Event=%d"),
                    ReplyID.IsEmpty() ? TEXT("<none>") : *ReplyID, Frame.Event);
                break;
            }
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
                    TEXT("TTS LATE PACKET DROPPED Reason=InterruptedReply ReplyID=%s Event=%d Generation=%llu"),
                    ResponsePlaybackState->InterruptedReplyID.IsEmpty()
                        ? TEXT("<none>") : *ResponsePlaybackState->InterruptedReplyID,
                    Frame.Event, ResponsePlaybackState->Generation);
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
        {
        const TSharedPtr<FJsonObject> Payload = FindPayloadObject(ParseJsonObject(Frame.PayloadAsUtf8()));
        const FString QuestionID = GetString(Payload, TEXT("question_id"));
        const FString ReplyID = GetString(Payload, TEXT("reply_id"));
        if (ResponsePlaybackState.IsValid() &&
            !ResponsePlaybackState->ShouldAcceptControlEvent(QuestionID, ReplyID))
        {
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("TTS LATE PACKET DROPPED Reason=InterruptedReply ReplyID=%s Event=%d"),
                ReplyID.IsEmpty() ? TEXT("<none>") : *ReplyID, Frame.Event);
            break;
        }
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
        }
    default:
        UE_LOG(LogDoubaoRealtime, Verbose, TEXT("Ignoring unhandled protocol event %d"), Frame.Event);
        break;
    }
}

bool UDoubaoRealtimeSubsystem::SendJsonEvent(
    int32 EventID,
    const FString& JsonPayload,
    const FString& EventSessionID,
    uint64* OutSequence)
{
    if (!WebSocketClient.IsValid())
    {
        ReportError(EventID, 0, TEXT("WebSocket client is unavailable"));
        return false;
    }

    const TArray<uint8> Frame = FDoubaoBinaryProtocol::BuildJsonEvent(EventID, JsonPayload, EventSessionID);
    const uint64 Sequence = OutboundSequence.IsValid() ? OutboundSequence->Next() : 0;
    if (OutSequence)
    {
        *OutSequence = Sequence;
    }
    FTCHARToUTF8 PayloadUtf8(*JsonPayload);
    if (EventID == DoubaoEvent::EndASR && PTTDiagnostics.IsValid())
    {
        PTTDiagnostics->Event400TxSequence = Sequence;
        PTTDiagnostics->Event400ThreadID = FPlatformTLS::GetCurrentThreadId();
        const uint64 PendingPackets = PTTDiagnostics->GetPendingAudioPackets();
        const FString EndASRDiagnostics = FString::Printf(
            TEXT("TX EndASR Turn=%llu Seq=%llu Event=400 Queued=%llu Dequeued=%llu Sent=%llu PendingAudioPackets=%llu DiscardedAfterDrain=%llu ThreadId=%u GameThread=%s"),
            PTTDiagnostics->TurnID, Sequence, PTTDiagnostics->PacketsQueued,
            PTTDiagnostics->PacketsDequeued, PTTDiagnostics->PacketsSent, PendingPackets,
            PTTDiagnostics->DiscardedPacketsAfterDrain, PTTDiagnostics->Event400ThreadID,
            IsInGameThread() ? TEXT("true") : TEXT("false"));
        if (PendingPackets > 0)
        {
            UE_LOG(LogDoubaoRealtime, Warning, TEXT("%s"), *EndASRDiagnostics);
            UE_LOG(LogDoubaoRealtime, Warning, TEXT("EndASR Sent While Audio Queue Not Empty"));
        }
        else
        {
            UE_LOG(LogDoubaoRealtime, Log, TEXT("%s"), *EndASRDiagnostics);
        }
    }
    FString Error;
    if (!WebSocketClient->SendBinary(Frame, Error, EventID, Sequence, PayloadUtf8.Length()))
    {
        ReportError(EventID, 0, Error);
        return false;
    }
    if (EventID == DoubaoEvent::EndASR && TransportTurnDiagnostics.IsValid())
    {
        const uint64 InboundFrameSequence = InboundTransportDiagnostics.IsValid()
            ? InboundTransportDiagnostics->InboundWebSocketFrameSequence : 0;
        const uint64 ParseSuccessCount = InboundTransportDiagnostics.IsValid()
            ? InboundTransportDiagnostics->ProtocolParseSuccessCount : 0;
        const uint64 ParseFailureCount = InboundTransportDiagnostics.IsValid()
            ? InboundTransportDiagnostics->ProtocolParseFailureCount : 0;
        const uint64 ASREventCount = InboundTransportDiagnostics.IsValid()
            ? InboundTransportDiagnostics->ASREventCount : 0;
        TransportTurnDiagnostics->MarkEvent400(
            InboundFrameSequence,
            FPlatformTime::Seconds(),
            ParseSuccessCount,
            ParseFailureCount,
            ASREventCount);
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("EVENT400 INBOUND SNAPSHOT Turn=%llu InboundFrameSeqAtTurnStart=%llu InboundFrameSeqAtEvent400=%llu ParseSuccessAtEvent400=%llu ParseFailureAtEvent400=%llu ASREventsAtEvent400=%llu Event400Time=%.6f"),
            TransportTurnDiagnostics->TurnID,
            TransportTurnDiagnostics->InboundFrameSeqAtTurnStart,
            TransportTurnDiagnostics->InboundFrameSeqAtEvent400,
            TransportTurnDiagnostics->ProtocolParseSuccessCountAtEvent400,
            TransportTurnDiagnostics->ProtocolParseFailureCountAtEvent400,
            TransportTurnDiagnostics->ASREventCountAtEvent400,
            TransportTurnDiagnostics->Event400SendTime);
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
    const uint64 Sequence = OutboundSequence.IsValid() ? OutboundSequence->Next() : 0;
    const uint32 ThreadID = FPlatformTLS::GetCurrentThreadId();
    FString Error;
    if (!WebSocketClient->SendBinary(
        Frame, Error, DoubaoEvent::TaskRequest, Sequence, PcmBytes.Num()))
    {
        if (!bAudioSendFailureLogged)
        {
            bAudioSendFailureLogged = true;
            ReportError(DoubaoEvent::TaskRequest, 0, Error, false);
        }
        return false;
    }

    ++AudioPacketsSent;
    if (TransportTurnDiagnostics.IsValid())
    {
        TransportTurnDiagnostics->LastAudioSendTime = FPlatformTime::Seconds();
    }
    if (AudioSummaryFirstTxSequence == 0)
    {
        AudioSummaryFirstTxSequence = Sequence;
    }
    if (PTTDiagnostics.IsValid())
    {
        PTTDiagnostics->PacketsSent = AudioPacketsSent;
        PTTDiagnostics->AudioSendThreadID = ThreadID;
        if (PTTDiagnostics->FirstAudioTxSequence == 0)
        {
            PTTDiagnostics->FirstAudioTxSequence = Sequence;
        }
        PTTDiagnostics->LastAudioTxSequence = Sequence;
    }
    if (!bAudioTaskRequestStarted)
    {
        bAudioTaskRequestStarted = true;
        if (NoContentReset.IsValid() && NoContentReset->GetBarrierStartTime() > 0.0)
        {
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("NoContentResetToFirstAudioMs=%.1f PreviousTurn=%llu Event515TxSeq=%llu FirstAudioTxSeq=%llu"),
                (FPlatformTime::Seconds() - NoContentReset->GetBarrierStartTime()) * 1000.0,
                NoContentReset->GetSourceTurnID(),
                NoContentReset->GetEvent515TxSequence(),
                Sequence);
        }
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("TX Audio First Turn=%llu Seq=%llu Event=200 PayloadBytes=%d SessionID=%s ThreadId=%u GameThread=%s"),
            PTTDiagnostics.IsValid() ? PTTDiagnostics->TurnID : 0,
            Sequence,
            PcmBytes.Num(),
            *SessionID,
            ThreadID,
            IsInGameThread() ? TEXT("true") : TEXT("false"));
    }
    return true;
}

bool UDoubaoRealtimeSubsystem::PumpMicrophonePackets(float DeltaTime)
{
    if (!IsSessionActive() || !MicrophoneCapture.IsValid() ||
        (!IsVoiceActivityMode() && !bIsTalking) ||
        (!IsVoiceActivityMode() && RuntimeInputMode == EDoubaoInputMode::PushToTalk && PTTTurnController.IsValid() &&
            !PTTTurnController->IsCapturingOrStopPending()))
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
            const bool bResumeUpload = MicrophoneCapture->IsAudioUploadEnabled();
            if (MicrophoneCapture->Restart(RestartError))
            {
                MicrophoneCapture->SetAudioUploadEnabled(bResumeUpload);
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
    if (RuntimeInputMode == EDoubaoInputMode::PushToTalk && PTTTurnController.IsValid() &&
        PTTTurnController->IsStopPending())
    {
        const UDoubaoRealtimeSettings* Settings = GetDefault<UDoubaoRealtimeSettings>();
        const double MinimumDuration = FMath::Clamp(
            static_cast<double>(Settings->MinPushToTalkDurationSeconds), 1.0, 3.0);
        if (PTTTurnController->HasReachedMinimumDuration(FPlatformTime::Seconds(), MinimumDuration))
        {
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("PTT Minimum Duration Reached Turn=%llu Elapsed=%.2fs Finalizing Stop"),
                PTTTurnController->GetTurnID(),
                FPlatformTime::Seconds() - PTTTurnController->GetStartTime());
            FinalizeStopTalking();
            return false;
        }
    }
    return true;
}

int32 UDoubaoRealtimeSubsystem::DrainMicrophonePackets(int32 MaxPackets, bool bBypassVoiceActivity)
{
    if (!MicrophoneCapture.IsValid() || MaxPackets <= 0)
    {
        return 0;
    }

    TArray<uint8> Packet;
    int32 PacketsDequeuedThisCall = 0;
    while (PacketsDequeuedThisCall < MaxPackets && MicrophoneCapture->DequeuePacket(Packet))
    {
        if (IsVoiceActivityMode() && !bBypassVoiceActivity)
        {
            ProcessVoiceActivityPacket(Packet);
        }
        else if (MicrophoneCapture->IsAudioUploadEnabled() || (bBypassVoiceActivity && bIsTalking))
        {
            if (PTTDiagnostics.IsValid())
            {
                PTTDiagnostics->AnalyzePcm16Le(Packet, FPlatformTime::Seconds());
            }
            SendAudioEvent(Packet);
        }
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

    const uint64 IntervalPacketsSent = AudioPacketsSent - PreviousPacketsSent;
    if (PTTDiagnostics.IsValid() && IntervalPacketsSent > 0)
    {
        const uint64 SeqLast = PTTDiagnostics->LastAudioTxSequence;
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("TX Audio Summary Turn=%llu SeqFirst=%llu SeqLast=%llu Packets=%llu"),
            PTTDiagnostics->TurnID, AudioSummaryFirstTxSequence, SeqLast, IntervalPacketsSent);
    }

    PreviousCapturedFrames = Stats.CapturedFrames;
    PreviousCapturedSamples = Stats.CapturedSamples;
    PreviousPcmBytesGenerated = Stats.PcmBytesGenerated;
    PreviousPacketsQueued = Stats.PacketsQueued;
    PreviousPacketsDequeued = Stats.PacketsDequeued;
    PreviousPacketsSent = AudioPacketsSent;
    AudioSummaryFirstTxSequence = 0;
    LastAudioStatisticsTime = Now;
}

bool UDoubaoRealtimeSubsystem::StopAudioInput(bool bSendEndASR, bool bKeepCapture)
{
    const bool bWasTalking = bIsTalking;
    bool bEndASRSent = false;
    if (!bKeepCapture && MicrophonePumpHandle.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(MicrophonePumpHandle);
        MicrophonePumpHandle.Reset();
    }
    if (MicrophoneCapture.IsValid())
    {
        if (bKeepCapture)
        {
            DrainMicrophonePackets(MAX_int32, true);
            MicrophoneCapture->SetAudioUploadEnabled(false);
        }
        else
        {
            MicrophoneCapture->Stop();
            DrainMicrophonePackets(MAX_int32, true);
        }
        const FDoubaoMicrophoneStatistics Stats = MicrophoneCapture->GetStatistics();
        const int32 DiscardedAfterDrain = bKeepCapture ? 0 : MicrophoneCapture->DiscardPendingPackets();
        if (PTTDiagnostics.IsValid())
        {
            PTTDiagnostics->FinalStopTime = FPlatformTime::Seconds();
            PTTDiagnostics->CapturedFrames = Stats.CapturedFrames;
            PTTDiagnostics->CapturedSamples = Stats.CapturedSamples;
            PTTDiagnostics->PcmBytesGenerated = Stats.PcmBytesGenerated;
            PTTDiagnostics->PacketsQueued = Stats.PacketsQueued;
            PTTDiagnostics->PacketsDequeued = Stats.PacketsDequeued;
            PTTDiagnostics->PacketsSent = AudioPacketsSent;
            PTTDiagnostics->DiscardedPacketsAfterDrain = static_cast<uint64>(DiscardedAfterDrain);
        }
        if (bWasTalking)
        {
            LogAudioStatistics(true);
            if (PTTDiagnostics.IsValid() && PTTDiagnostics->LastAudioTxSequence > 0)
            {
                UE_LOG(LogDoubaoRealtime, Log,
                    TEXT("TX Audio Final Turn=%llu Seq=%llu Event=200 ThreadId=%u GameThread=%s"),
                    PTTDiagnostics->TurnID,
                    PTTDiagnostics->LastAudioTxSequence,
                    PTTDiagnostics->AudioSendThreadID,
                    IsInGameThread() ? TEXT("true") : TEXT("false"));
            }
            LogPTTAudioSummary();
        }
        if (DiscardedAfterDrain > 0)
        {
            UE_LOG(LogDoubaoRealtime, Warning,
                TEXT("Audio packets arrived after Drain before Event400 DiscardedPackets=%d"),
                DiscardedAfterDrain);
        }
    }
    bIsTalking = false;
    if (bSendEndASR && bWasTalking && IsSessionActive() &&
        (RuntimeInputMode == EDoubaoInputMode::PushToTalk || IsVoiceActivityMode()))
    {
        if (SendJsonEvent(DoubaoEvent::EndASR, TEXT("{}"), SessionID))
        {
            bEndASRSent = true;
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
    return bEndASRSent;
}

void UDoubaoRealtimeSubsystem::ShutdownSessionAudio()
{
    bBargeInCommittedForCurrentTurn = false;
    BargeInCandidateStartTime = 0.0;
    if (VoiceActivityDetector.IsValid())
    {
        VoiceActivityDetector->Disable();
    }
    ResetPTTTurnState();
    ClearPendingChatResponses();
    ClearASRState();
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

void UDoubaoRealtimeSubsystem::HandleASRResponse(const TSharedPtr<FJsonObject>& Payload)
{
    if (!Payload.IsValid())
    {
        return;
    }

    FString PayloadQuestionID = GetString(Payload, TEXT("question_id"));
    const TArray<TSharedPtr<FJsonValue>>* Results = nullptr;
    if (Payload->TryGetArrayField(TEXT("results"), Results) && Results)
    {
        for (const TSharedPtr<FJsonValue>& Value : *Results)
        {
            const TSharedPtr<FJsonObject> ResultObject = Value.IsValid() ? Value->AsObject() : nullptr;
            if (!ResultObject.IsValid())
            {
                continue;
            }

            FDoubaoASRResult Result;
            Result.Text = GetString(ResultObject, TEXT("text"));
            if (Result.Text.IsEmpty())
            {
                Result.Text = GetString(ResultObject, TEXT("content"));
            }
            Result.QuestionID = GetString(ResultObject, TEXT("question_id"));
            if (Result.QuestionID.IsEmpty())
            {
                Result.QuestionID = PayloadQuestionID;
            }
            ResultObject->TryGetBoolField(TEXT("is_interim"), Result.bIsInterim);
            if (!Result.Text.IsEmpty())
            {
                if (ASRState.IsValid())
                {
                    ASRState->Observe(Result.QuestionID, Result.Text, Result.bIsInterim);
                }
                if (PTTDiagnostics.IsValid())
                {
                    PTTDiagnostics->QuestionID = Result.QuestionID;
                    PTTDiagnostics->LatestASRTextChars = Result.Text.Len();
                    if (!Result.bIsInterim)
                    {
                        PTTDiagnostics->LatestFinalTextChars = Result.Text.Len();
                    }
                }
                OnASRText.Broadcast(Result);
            }
        }
        return;
    }

    FDoubaoASRResult Result;
    Result.Text = GetString(Payload, TEXT("text"));
    if (Result.Text.IsEmpty())
    {
        Result.Text = GetString(Payload, TEXT("content"));
    }
    Result.QuestionID = PayloadQuestionID;
    Payload->TryGetBoolField(TEXT("is_interim"), Result.bIsInterim);
    if (!Result.Text.IsEmpty())
    {
        if (ASRState.IsValid())
        {
            ASRState->Observe(Result.QuestionID, Result.Text, Result.bIsInterim);
        }
        if (PTTDiagnostics.IsValid())
        {
            PTTDiagnostics->QuestionID = Result.QuestionID;
            PTTDiagnostics->LatestASRTextChars = Result.Text.Len();
            if (!Result.bIsInterim)
            {
                PTTDiagnostics->LatestFinalTextChars = Result.Text.Len();
            }
        }
        OnASRText.Broadcast(Result);
    }
}

void UDoubaoRealtimeSubsystem::LogASRParsedPayload(
    int32 EventID,
    const FDoubaoParsedFrame& Frame,
    const TSharedPtr<FJsonObject>& Payload)
{
    if (!Payload.IsValid())
    {
        UE_LOG(LogDoubaoRealtime, Warning,
            TEXT("ASR Payload Event=%d Parse=Invalid PayloadBytes=%d"), EventID, Frame.Payload.Num());
        return;
    }

    TSharedPtr<FJsonObject> Detail = Payload;
    const TArray<TSharedPtr<FJsonValue>>* Results = nullptr;
    int32 ResultCount = 0;
    if (Payload->TryGetArrayField(TEXT("results"), Results) && Results)
    {
        ResultCount = Results->Num();
        if (!Results->IsEmpty() && (*Results)[0].IsValid() && (*Results)[0]->Type == EJson::Object)
        {
            Detail = (*Results)[0]->AsObject();
        }
    }

    FString QuestionID = GetString(Detail, TEXT("question_id"));
    if (QuestionID.IsEmpty())
    {
        QuestionID = GetString(Payload, TEXT("question_id"));
    }
    FString Text = GetString(Detail, TEXT("text"));
    if (Text.IsEmpty()) Text = GetString(Detail, TEXT("content"));
    if (Text.IsEmpty()) Text = GetString(Detail, TEXT("utterance"));
    if (Text.IsEmpty()) Text = GetString(Detail, TEXT("result"));
    const FString FinalText = GetString(Detail, TEXT("final_text"));
    bool bIsInterim = false;
    bool bIsFinal = false;
    const bool bHasInterim = Detail->TryGetBoolField(TEXT("is_interim"), bIsInterim);
    const bool bHasFinal = Detail->TryGetBoolField(TEXT("is_final"), bIsFinal);
    double Confidence = 0.0;
    const bool bHasConfidence = Detail->TryGetNumberField(TEXT("confidence"), Confidence);
    double Code = 0.0;
    const bool bHasCode = Detail->TryGetNumberField(TEXT("code"), Code) || Payload->TryGetNumberField(TEXT("code"), Code);
    FString Status = GetString(Detail, TEXT("status"));
    if (Status.IsEmpty()) Status = GetString(Payload, TEXT("status"));
    FString Reason = GetString(Detail, TEXT("reason"));
    if (Reason.IsEmpty()) Reason = GetString(Payload, TEXT("reason"));
    FString Error = GetString(Detail, TEXT("error"));
    if (Error.IsEmpty()) Error = GetString(Payload, TEXT("error"));

    const FString SafeText = Text.Left(256).ReplaceCharWithEscapedChar();
    const FString SafeFinalText = FinalText.Left(256).ReplaceCharWithEscapedChar();
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("ASR Payload Event=%d QuestionID=%s Text=\"%s\" FinalText=\"%s\" IsInterim=%s IsFinal=%s Confidence=%s Results=%d Status=%s Code=%s Reason=%s Error=%s PayloadBytes=%d"),
        EventID,
        QuestionID.IsEmpty() ? TEXT("<none>") : *QuestionID,
        *SafeText,
        *SafeFinalText,
        bHasInterim ? (bIsInterim ? TEXT("true") : TEXT("false")) : TEXT("<unset>"),
        bHasFinal ? (bIsFinal ? TEXT("true") : TEXT("false")) : TEXT("<unset>"),
        bHasConfidence ? *FString::Printf(TEXT("%.4f"), Confidence) : TEXT("<unset>"),
        ResultCount,
        Status.IsEmpty() ? TEXT("<unset>") : *Status,
        bHasCode ? *FString::Printf(TEXT("%.0f"), Code) : TEXT("<unset>"),
        Reason.IsEmpty() ? TEXT("<unset>") : *Reason,
        Error.IsEmpty() ? TEXT("<unset>") : *Error,
        Frame.Payload.Num());

    if (PTTDiagnostics.IsValid() && !QuestionID.IsEmpty())
    {
        PTTDiagnostics->QuestionID = QuestionID;
    }
}

void UDoubaoRealtimeSubsystem::LogPTTAudioSummary() const
{
    if (!PTTDiagnostics.IsValid())
    {
        return;
    }
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("PTT Audio Summary Turn=%llu Duration=%.2fs CapturedFrames=%llu CapturedSamples=%llu PCMBytes=%llu PacketsQueued=%llu PacketsDequeued=%llu PacketsSent=%llu Peak=%.4f RMS=%.4f MeanAbs=%.4f ActiveFrames=%llu TotalFrames=%llu ActiveRatio=%.3f MaxActiveRunMs=%.0f"),
        PTTDiagnostics->TurnID,
        PTTDiagnostics->FinalStopTime - PTTDiagnostics->StartTime,
        PTTDiagnostics->CapturedFrames,
        PTTDiagnostics->CapturedSamples,
        PTTDiagnostics->PcmBytesGenerated,
        PTTDiagnostics->PacketsQueued,
        PTTDiagnostics->PacketsDequeued,
        PTTDiagnostics->PacketsSent,
        PTTDiagnostics->PeakAmplitude,
        PTTDiagnostics->GetRmsAmplitude(),
        PTTDiagnostics->GetMeanAbsoluteAmplitude(),
        PTTDiagnostics->ActiveFrameCount,
        PTTDiagnostics->TotalAnalyzedFrames,
        PTTDiagnostics->GetActiveRatio(),
        PTTDiagnostics->GetMaxActiveRunMs());
}

void UDoubaoRealtimeSubsystem::LogPTTASREventSummary() const
{
    if (!PTTDiagnostics.IsValid())
    {
        return;
    }
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("PTT ASR Event Summary Turn=%llu Event450=%d Event451=%d Event459=%d ASRTextChars=%d FinalTextChars=%d Outcome=%s"),
        PTTDiagnostics->TurnID,
        PTTDiagnostics->Event450Count,
        PTTDiagnostics->Event451Count,
        PTTDiagnostics->Event459Count,
        PTTDiagnostics->LatestASRTextChars,
        PTTDiagnostics->LatestFinalTextChars,
        DoubaoASRTurnOutcomeToString(PTTDiagnostics->Outcome));
}

void UDoubaoRealtimeSubsystem::LogASRTimeoutDiagnostics() const
{
    if (!PTTDiagnostics.IsValid())
    {
        return;
    }
    UE_LOG(LogDoubaoRealtime, Error,
        TEXT("ASR TURN TIMEOUT DIAGNOSTICS Turn=%llu CaptureDuration=%.2fs Peak=%.4f RMS=%.4f MeanAbs=%.4f ActiveRatio=%.3f MaxActiveRunMs=%.0f PacketsQueued=%llu PacketsDequeued=%llu PacketsSent=%llu DiscardedAfterDrain=%llu FirstAudioTxSeq=%llu LastAudioTxSeq=%llu Event400TxSeq=%llu PendingAudioPackets=%llu Event450=%d Event451=%d Event459=%d ASRTextChars=%d FinalTextChars=%d PTTState=%s SessionID=%s WebSocketConnected=%s SessionActive=%s AudioSendThreadId=%u Event400ThreadId=%u"),
        PTTDiagnostics->TurnID,
        PTTDiagnostics->FinalStopTime - PTTDiagnostics->StartTime,
        PTTDiagnostics->PeakAmplitude,
        PTTDiagnostics->GetRmsAmplitude(),
        PTTDiagnostics->GetMeanAbsoluteAmplitude(),
        PTTDiagnostics->GetActiveRatio(),
        PTTDiagnostics->GetMaxActiveRunMs(),
        PTTDiagnostics->PacketsQueued,
        PTTDiagnostics->PacketsDequeued,
        PTTDiagnostics->PacketsSent,
        PTTDiagnostics->DiscardedPacketsAfterDrain,
        PTTDiagnostics->FirstAudioTxSequence,
        PTTDiagnostics->LastAudioTxSequence,
        PTTDiagnostics->Event400TxSequence,
        PTTDiagnostics->GetPendingAudioPackets(),
        PTTDiagnostics->Event450Count,
        PTTDiagnostics->Event451Count,
        PTTDiagnostics->Event459Count,
        PTTDiagnostics->LatestASRTextChars,
        PTTDiagnostics->LatestFinalTextChars,
        PTTTurnController.IsValid() ? DoubaoPTTTurnStateToString(PTTTurnController->GetState()) : TEXT("<none>"),
        SessionID.IsEmpty() ? TEXT("<none>") : *SessionID,
        IsConnected() ? TEXT("true") : TEXT("false"),
        IsSessionActive() ? TEXT("true") : TEXT("false"),
        PTTDiagnostics->AudioSendThreadID,
        PTTDiagnostics->Event400ThreadID);

    if (!InboundTransportDiagnostics.IsValid() || !TransportTurnDiagnostics.IsValid())
    {
        UE_LOG(LogDoubaoRealtime, Error,
            TEXT("ASR TURN TIMEOUT TRANSPORT unavailable Reason=DiagnosticsNotInitialized"));
        return;
    }

    const double Now = FPlatformTime::Seconds();
    const uint64 CurrentInboundSequence = InboundTransportDiagnostics->InboundWebSocketFrameSequence;
    const uint64 FramesAfterEvent400 =
        TransportTurnDiagnostics->GetFramesReceivedAfterEvent400(CurrentInboundSequence);
    const uint64 ParseSuccessesAfterEvent400 =
        TransportTurnDiagnostics->GetProtocolParseSuccessesAfterEvent400(
            InboundTransportDiagnostics->ProtocolParseSuccessCount);
    const uint64 ParseFailuresAfterEvent400 =
        TransportTurnDiagnostics->GetProtocolParseFailuresAfterEvent400(
            InboundTransportDiagnostics->ProtocolParseFailureCount);
    const uint64 ASREventsAfterEvent400 =
        TransportTurnDiagnostics->GetASREventsAfterEvent400(InboundTransportDiagnostics->ASREventCount);
    const double LastFrameAge = InboundTransportDiagnostics->LastWSFrameTimestamp > 0.0
        ? Now - InboundTransportDiagnostics->LastWSFrameTimestamp : -1.0;
    const double Event400ToTimeout = TransportTurnDiagnostics->Event400SendTime > 0.0
        ? Now - TransportTurnDiagnostics->Event400SendTime : -1.0;
    const double Event400ToLastInbound = TransportTurnDiagnostics->Event400SendTime > 0.0 &&
        InboundTransportDiagnostics->LastWSFrameTimestamp > 0.0
        ? InboundTransportDiagnostics->LastWSFrameTimestamp - TransportTurnDiagnostics->Event400SendTime
        : -1.0;
    const double TurnStartToEvent400 = TransportTurnDiagnostics->TurnStartTime > 0.0 &&
        TransportTurnDiagnostics->Event400SendTime > 0.0
        ? TransportTurnDiagnostics->Event400SendTime - TransportTurnDiagnostics->TurnStartTime : -1.0;
    const double LastAudioToEvent400 = TransportTurnDiagnostics->LastAudioSendTime > 0.0 &&
        TransportTurnDiagnostics->Event400SendTime > 0.0
        ? TransportTurnDiagnostics->Event400SendTime - TransportTurnDiagnostics->LastAudioSendTime : -1.0;
    const double Event400ToFirstASRFrame = TransportTurnDiagnostics->Event400SendTime > 0.0 &&
        TransportTurnDiagnostics->FirstASRServerFrameTime > 0.0
        ? TransportTurnDiagnostics->FirstASRServerFrameTime - TransportTurnDiagnostics->Event400SendTime : -1.0;

    UE_LOG(LogDoubaoRealtime, Error,
        TEXT("ASR TURN TIMEOUT TRANSPORT Turn=%llu Event400TxSeq=%llu InboundFrameSeqAtTurnStart=%llu InboundFrameSeqAtEvent400=%llu CurrentInboundFrameSeq=%llu FramesReceivedAfterEvent400=%llu ParseSuccessAfterEvent400=%llu ParseFailureAfterEvent400=%llu ASREventsAfterEvent400=%llu LastWSFrameSeq=%llu LastWSFrameTimestamp=%.6f LastWSFrameAge=%.3fs LastWSFrameBytes=%d LastWSFrameFirstHeaderBytes=%s TurnStartToEvent400=%.3fs LastAudioToEvent400=%.3fs Event400ToTimeout=%.3fs Event400ToLastInbound=%.3fs Event400ToFirstASRServerFrame=%.3fs"),
        TransportTurnDiagnostics->TurnID,
        PTTDiagnostics->Event400TxSequence,
        TransportTurnDiagnostics->InboundFrameSeqAtTurnStart,
        TransportTurnDiagnostics->InboundFrameSeqAtEvent400,
        CurrentInboundSequence,
        FramesAfterEvent400,
        ParseSuccessesAfterEvent400,
        ParseFailuresAfterEvent400,
        ASREventsAfterEvent400,
        InboundTransportDiagnostics->LastWSFrameSeq,
        InboundTransportDiagnostics->LastWSFrameTimestamp,
        LastFrameAge,
        InboundTransportDiagnostics->LastWSFrameBytes,
        InboundTransportDiagnostics->LastWSFrameFirstHeaderBytes.IsEmpty()
            ? TEXT("<none>") : *InboundTransportDiagnostics->LastWSFrameFirstHeaderBytes,
        TurnStartToEvent400,
        LastAudioToEvent400,
        Event400ToTimeout,
        Event400ToLastInbound,
        Event400ToFirstASRFrame);

    if (FramesAfterEvent400 == 0)
    {
        UE_LOG(LogDoubaoRealtime, Error,
            TEXT("NO SERVER FRAMES AFTER ENDASR Turn=%llu WebSocketConnected=%s SessionActive=%s"),
            TransportTurnDiagnostics->TurnID,
            IsConnected() ? TEXT("true") : TEXT("false"),
            IsSessionActive() ? TEXT("true") : TEXT("false"));
    }
    else if (ParseFailuresAfterEvent400 > 0)
    {
        UE_LOG(LogDoubaoRealtime, Error,
            TEXT("PARSER_DROP_RISK Turn=%llu FramesAfterEvent400=%llu ParseFailureAfterEvent400=%llu"),
            TransportTurnDiagnostics->TurnID, FramesAfterEvent400, ParseFailuresAfterEvent400);
    }
    else if (ASREventsAfterEvent400 == 0)
    {
        UE_LOG(LogDoubaoRealtime, Error,
            TEXT("SERVER FRAME RECEIVED BUT NO ASR EVENT PARSED Turn=%llu FramesAfterEvent400=%llu ParseSuccessAfterEvent400=%llu LastParsedFrameSeq=%llu LastParsedMessageType=%u LastParseSuccess=true LastParsedEvent=%d LastParsedPayloadBytes=%d"),
            TransportTurnDiagnostics->TurnID,
            FramesAfterEvent400,
            ParseSuccessesAfterEvent400,
            InboundTransportDiagnostics->LastParsedFrameSeq,
            InboundTransportDiagnostics->LastParsedMessageType,
            InboundTransportDiagnostics->LastParsedEventID,
            InboundTransportDiagnostics->LastParsedPayloadBytes);
    }
}

void UDoubaoRealtimeSubsystem::TraceRawServerEvent(const FDoubaoParsedFrame& Frame)
{
    const double Now = FPlatformTime::Seconds();
    LastRawServerEvent = Frame.Event;
    LastRawServerEventTime = Now;
    LastRawServerSessionID = Frame.SessionID;
    if (PTTDiagnostics.IsValid() && PTTDiagnostics->TurnID > 0 &&
        (Frame.SessionID.IsEmpty() || SessionID.IsEmpty() || Frame.SessionID == SessionID))
    {
        PTTDiagnostics->CountRawEvent(Frame.Event);
    }

    const TCHAR* CurrentPTTState = TEXT("<none>");
    uint64 CurrentTurn = 0;
    if (PTTTurnController.IsValid())
    {
        CurrentPTTState = DoubaoPTTTurnStateToString(PTTTurnController->GetState());
        CurrentTurn = PTTTurnController->GetTurnID();
    }

    if (Frame.Event == DoubaoEvent::TTSResponse)
    {
        ++RawTTSAudioPackets;
        RawTTSAudioBytes += Frame.Payload.Num();
        if (!bRawTTSAudioFirstLogged)
        {
            bRawTTSAudioFirstLogged = true;
            LastRawTTSAudioTraceTime = Now;
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("RX EVENT TTS Audio First Event=352 SessionID=%s PayloadBytes=%d CurrentSessionID=%s PTTState=%s"),
                Frame.SessionID.IsEmpty() ? TEXT("<none>") : *Frame.SessionID,
                Frame.Payload.Num(),
                SessionID.IsEmpty() ? TEXT("<none>") : *SessionID,
                CurrentPTTState);
        }
        else if (Now - LastRawTTSAudioTraceTime >= 1.0)
        {
            UE_LOG(LogDoubaoRealtime, Log,
                TEXT("RX EVENT TTS Audio Summary Event=352 SessionID=%s Packets=%llu Bytes=%llu"),
                Frame.SessionID.IsEmpty() ? TEXT("<none>") : *Frame.SessionID,
                RawTTSAudioPackets,
                RawTTSAudioBytes);
            LastRawTTSAudioTraceTime = Now;
            RawTTSAudioPackets = 0;
            RawTTSAudioBytes = 0;
        }
        return;
    }

    if (RawTTSAudioPackets > 0)
    {
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("RX EVENT TTS Audio Summary Event=352 SessionID=%s Packets=%llu Bytes=%llu"),
            LastRawServerSessionID.IsEmpty() ? TEXT("<none>") : *LastRawServerSessionID,
            RawTTSAudioPackets,
            RawTTSAudioBytes);
        RawTTSAudioPackets = 0;
        RawTTSAudioBytes = 0;
    }
    if (Frame.Event == DoubaoEvent::TTSEnded)
    {
        bRawTTSAudioFirstLogged = false;
    }

    const bool bImportantEvent =
        Frame.Event == DoubaoEvent::ConnectionStarted ||
        Frame.Event == DoubaoEvent::ConnectionFinished ||
        Frame.Event == DoubaoEvent::SessionStarted ||
        Frame.Event == DoubaoEvent::SessionFinished ||
        Frame.Event == DoubaoEvent::SessionFailed ||
        Frame.Event == DoubaoEvent::ASRInfo ||
        Frame.Event == DoubaoEvent::ASRResponse ||
        Frame.Event == DoubaoEvent::ASREnded ||
        Frame.Event == DoubaoEvent::TTSSentenceStart ||
        Frame.Event == DoubaoEvent::TTSSentenceEnd ||
        Frame.Event == DoubaoEvent::TTSEnded ||
        Frame.Event == DoubaoEvent::ChatResponse ||
        Frame.Event == DoubaoEvent::ChatEnded ||
        Frame.Event == DoubaoEvent::DialogCommonError;
    const TCHAR* SessionText = Frame.SessionID.IsEmpty() ? TEXT("<none>") : *Frame.SessionID;
    const TCHAR* CurrentSessionText = SessionID.IsEmpty() ? TEXT("<none>") : *SessionID;
    if (bImportantEvent)
    {
        UE_LOG(LogDoubaoRealtime, Log,
            TEXT("RX EVENT Event=%d MessageType=%u SessionID=%s PayloadBytes=%d CurrentSessionID=%s PTTState=%s Turn=%llu"),
            Frame.Event,
            static_cast<uint8>(Frame.MessageType),
            SessionText,
            Frame.Payload.Num(),
            CurrentSessionText,
            CurrentPTTState,
            CurrentTurn);
    }
    else
    {
        UE_LOG(LogDoubaoRealtime, Verbose,
            TEXT("RX EVENT Event=%d MessageType=%u SessionID=%s PayloadBytes=%d CurrentSessionID=%s PTTState=%s Turn=%llu"),
            Frame.Event,
            static_cast<uint8>(Frame.MessageType),
            SessionText,
            Frame.Payload.Num(),
            CurrentSessionText,
            CurrentPTTState,
            CurrentTurn);
    }
}

bool UDoubaoRealtimeSubsystem::IsSessionScopedEvent(int32 EventID) const
{
    return EventID == DoubaoEvent::SessionStarted ||
        EventID == DoubaoEvent::SessionFinished ||
        EventID == DoubaoEvent::SessionFailed ||
        EventID == DoubaoEvent::UsageResponse ||
        EventID == DoubaoEvent::TTSSentenceStart ||
        EventID == DoubaoEvent::TTSSentenceEnd ||
        EventID == DoubaoEvent::TTSResponse ||
        EventID == DoubaoEvent::TTSEnded ||
        EventID == DoubaoEvent::ASRInfo ||
        EventID == DoubaoEvent::ASRResponse ||
        EventID == DoubaoEvent::ASREnded ||
        EventID == DoubaoEvent::ChatResponse ||
        EventID == DoubaoEvent::ChatEnded ||
        EventID == DoubaoEvent::DialogCommonError;
}

bool UDoubaoRealtimeSubsystem::ShouldIgnoreIncomingSessionEvent(const FDoubaoParsedFrame& Frame)
{
    if (!IsSessionScopedEvent(Frame.Event))
    {
        return false;
    }
    const double Now = FPlatformTime::Seconds();
    if (NoContentReset.IsValid() && NoContentReset->IsBlocking(Now))
    {
        UE_LOG(LogDoubaoRealtime, Warning,
            TEXT("TX Audio blocked Reason=NoContentResetBarrier PreviousTurn=%llu RemainingMs=%.1f"),
            NoContentReset->GetSourceTurnID(),
            FMath::Max(0.0, (NoContentReset->GetReadyTime() - Now) * 1000.0));
        return false;
    }

    if (!Frame.SessionID.IsEmpty() && RetiredSessionIDs.Contains(Frame.SessionID))
    {
        LogIgnoredIncomingEvent(Frame, TEXT("RetiredSession"));
        return true;
    }

    if (RecoveryState == EDoubaoSessionRecoveryState::RecoveringSession &&
        Frame.Event == DoubaoEvent::SessionStarted &&
        !RecoveryNewSessionID.IsEmpty() && Frame.SessionID != RecoveryNewSessionID)
    {
        LogIgnoredIncomingEvent(Frame, TEXT("RecoverySessionMismatch"));
        return true;
    }

    if (!Frame.SessionID.IsEmpty() && !SessionID.IsEmpty() && Frame.SessionID != SessionID)
    {
        LogIgnoredIncomingEvent(Frame, TEXT("SessionIDMismatch"));
        return true;
    }
    return false;
}

void UDoubaoRealtimeSubsystem::LogIgnoredIncomingEvent(const FDoubaoParsedFrame& Frame, const TCHAR* Reason) const
{
    UE_LOG(LogDoubaoRealtime, Log,
        TEXT("RX Event=%d IGNORED Reason=%s IncomingSessionID=%s CurrentSessionID=%s"),
        Frame.Event,
        Reason,
        Frame.SessionID.IsEmpty() ? TEXT("<none>") : *Frame.SessionID,
        SessionID.IsEmpty() ? TEXT("<none>") : *SessionID);
}

void UDoubaoRealtimeSubsystem::HandleServerCommonError(const FDoubaoParsedFrame& Frame)
{
    const TSharedPtr<FJsonObject> Payload = FindPayloadObject(ParseJsonObject(Frame.PayloadAsUtf8()));
    const int64 Code = Payload.IsValid() ? GetInteger(Payload, TEXT("code")) : Frame.ErrorCode;
    FString Message = GetString(Payload, TEXT("message"));
    if (Message.IsEmpty())
    {
        Message = GetString(Payload, TEXT("detail"));
    }
    if (Message.IsEmpty())
    {
        Message = TEXT("Server returned a common error");
    }
    UE_LOG(LogDoubaoRealtime, Error,
        TEXT("Server Common Error Event=599 Code=%lld Message=%s SessionID=%s CurrentPTTTurn=%llu PTTState=%s"),
        Code,
        *Message,
        Frame.SessionID.IsEmpty() ? TEXT("<none>") : *Frame.SessionID,
        PTTTurnController.IsValid() ? PTTTurnController->GetTurnID() : 0,
        PTTTurnController.IsValid()
            ? DoubaoPTTTurnStateToString(PTTTurnController->GetState())
            : TEXT("<none>"));
    ReportError(Frame.Event, static_cast<int32>(Code), Message, false);
}

void UDoubaoRealtimeSubsystem::ClearASRState()
{
    if (ASRState.IsValid())
    {
        ASRState->Clear();
    }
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
