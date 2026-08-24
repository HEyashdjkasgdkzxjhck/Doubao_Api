#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "DoubaoRealtimeTypes.h"
#include "DoubaoRealtimeSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDoubaoSimpleEvent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDoubaoErrorEvent, const FDoubaoErrorInfo&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDoubaoSessionEvent, const FDoubaoSessionInfo&, Session);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDoubaoASREvent, const FDoubaoASRResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDoubaoASRCompletedEvent, const FDoubaoASRResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDoubaoChatEvent, const FDoubaoChatResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDoubaoChatCompletedEvent, const FDoubaoChatResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDoubaoTTSEvent, const FDoubaoTTSInfo&, Info);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDoubaoUsageEvent, const FDoubaoUsageInfo&, Usage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDoubaoStateChangedEvent, EDoubaoRealtimeState, PreviousState, EDoubaoRealtimeState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDoubaoSessionPauseChangedEvent, bool, bPaused);

class FDoubaoWebSocketClient;
class FDoubaoMicrophoneCapture;
class FDoubaoAudioResampler;
class FDoubaoStreamingAudioPlayer;
struct FDoubaoResponsePlaybackState;
class FDoubaoChatResponseAggregator;
struct FDoubaoASRState;
class FDoubaoPTTTurnController;
class FDoubaoNoContentReset;
class FDoubaoNoContentRecovery;
class FDoubaoVoiceActivityDetector;
class FDoubaoLocalConversationPause;
struct FDoubaoPTTAudioDiagnostics;
struct FDoubaoOutboundSequence;
struct FDoubaoInboundTransportDiagnostics;
struct FDoubaoTransportTurnDiagnostics;
struct FDoubaoWebSocketLevelZeroFrame;
struct FDoubaoCompletedWebSocketMessage;
enum class EDoubaoSessionRecoveryState : uint8;
enum class EDoubaoSessionRecoveryReason : uint8;
struct FDoubaoParsedFrame;
class FJsonObject;

UCLASS(BlueprintType)
class DOUBAOREALTIME_API UDoubaoRealtimeSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    UDoubaoRealtimeSubsystem();
    virtual ~UDoubaoRealtimeSubsystem() override;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime")
    void Connect();

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime")
    void Disconnect();

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime")
    void StartSession();

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime")
    void FinishSession();

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime|Session Pause")
    void PauseSession();

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime|Session Pause")
    void ResumeSession();

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime|Session Pause")
    void SetSessionPaused(bool bPaused);

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime|Session Pause")
    void ToggleSessionPause();

    UFUNCTION(BlueprintPure, Category="Doubao Realtime|Session Pause")
    bool IsSessionPaused() const;

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime")
    void StartTalking();

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime")
    void StopTalking();

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime")
    void SendTextQuery(const FString& Text);

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime")
    void SendRAGText(const FString& ExternalRAG);

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime")
    void SayHello();

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime")
    void InterruptResponse();

    UFUNCTION(BlueprintPure, Category="Doubao Realtime")
    bool IsConnected() const;

    UFUNCTION(BlueprintPure, Category="Doubao Realtime")
    bool IsSessionActive() const;

    UFUNCTION(BlueprintPure, Category="Doubao Realtime")
    EDoubaoRealtimeState GetConnectionState() const;

    UFUNCTION(BlueprintPure, Category="Doubao Realtime")
    FString GetDialogID() const;

    UFUNCTION(BlueprintPure, Category="Doubao Realtime")
    FString GetSessionID() const;

    UFUNCTION(BlueprintPure, Category="Doubao Realtime")
    bool IsResponsePlaying() const;

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime|Runtime Settings")
    void SetBotName(const FString& Value);

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime|Runtime Settings")
    void SetSystemRole(const FString& Value);

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime|Runtime Settings")
    void SetSpeakingStyle(const FString& Value);

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime|Runtime Settings")
    void SetSpeaker(const FString& Value);

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime|Runtime Settings")
    void SetInputMode(EDoubaoInputMode Value);

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime|Runtime Settings")
    void SetLocalInputControlMode(EDoubaoLocalInputControlMode Value);

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime|Runtime Settings")
    void SetVoiceActivityParameters(float StartRmsThreshold, float EndRmsThreshold,
        int32 StartConfirmMs, int32 EndSilenceMs, int32 InPreRollMs, int32 InMinSpeechDurationMs);

    UFUNCTION(BlueprintCallable, Category="Doubao Realtime|Runtime Settings")
    void SetVoiceBargeInParameters(bool bEnabled, float StartRmsThreshold, int32 ConfirmMs);

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoSimpleEvent OnWebSocketConnected;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoSessionEvent OnConnectionStarted;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoErrorEvent OnConnectionFailed;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoSessionEvent OnSessionStarted;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoSessionEvent OnSessionFinished;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoErrorEvent OnSessionFailed;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoSimpleEvent OnASRStarted;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoASREvent OnASRText;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoASRCompletedEvent OnASRCompleted;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoSimpleEvent OnASREnded;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoChatEvent OnChatText;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoChatCompletedEvent OnChatCompleted;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoTTSEvent OnTTSStarted;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoTTSEvent OnTTSSentence;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoTTSEvent OnTTSEnded;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoSimpleEvent OnInterrupted;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoUsageEvent OnUsage;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoErrorEvent OnError;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoStateChangedEvent OnStateChanged;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoSimpleEvent OnSessionRecovering;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoSimpleEvent OnSessionRecovered;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Events")
    FDoubaoSimpleEvent OnSessionRecoveryFailed;

    UPROPERTY(BlueprintAssignable, Category="Doubao Realtime|Session Pause")
    FDoubaoSessionPauseChangedEvent OnSessionPauseChanged;

private:
    void SetState(EDoubaoRealtimeState NewState);
    void ConnectInternal();
    void ScheduleReconnect();
    void CancelReconnect();
    bool HandleReconnect(float DeltaTime);
    void HandleWebSocketConnected();
    void HandleWebSocketError(const FString& Message);
    void HandleWebSocketClosed(int32 StatusCode, const FString& Reason, bool bWasClean);
    void HandleLevelZeroWebSocketFrame(const FDoubaoWebSocketLevelZeroFrame& Frame);
    void HandleBinaryMessage(FDoubaoCompletedWebSocketMessage&& Message);
    bool SendJsonEvent(int32 EventID, const FString& JsonPayload, const FString& EventSessionID = FString(), uint64* OutSequence = nullptr);
    bool SendAudioEvent(TConstArrayView<uint8> PcmBytes);
    bool PumpMicrophonePackets(float DeltaTime);
    bool PumpResponsePlayback(float DeltaTime);
    int32 DrainMicrophonePackets(int32 MaxPackets, bool bBypassVoiceActivity = false);
    void LogAudioStatistics(bool bForce);
    bool StopAudioInput(bool bSendEndASR, bool bKeepCapture = false);
    void ShutdownSessionAudio();
    bool IsVoiceActivityMode() const;
    void ConfigureVoiceActivityDetector();
    bool StartVoiceActivityListening();
    bool BeginAudioTurn();
    void ProcessVoiceActivityPacket(TConstArrayView<uint8> Packet);
    void FinalizeVoiceActivityTurn();
    void ResetLocalSessionPause(bool bBroadcastChange);
    void LogLocalSessionPaused(const TCHAR* Reason) const;
    bool IsVoiceActivityTriggerSuppressed() const;
    bool IsTTSPlaybackActive() const;
    bool ShouldInterruptCurrentResponse() const;
    void InterruptCurrentResponseInternal(bool bSendClientInterrupt, const TCHAR* Reason = TEXT("Manual"));
    void RefreshResponsePlaybackState();
    void AppendChatFragment(const FDoubaoChatResult& Fragment);
    void CompleteChatResponse(const FString& QuestionID, const FString& ReplyID);
    void ClearPendingChatResponses();
    void HandleASRResponse(const TSharedPtr<FJsonObject>& Payload);
    void LogASRParsedPayload(int32 EventID, const FDoubaoParsedFrame& Frame, const TSharedPtr<FJsonObject>& Payload);
    void ClearASRState();
    void FinalizeStopTalking();
    bool HandlePTTWatchdog(float DeltaTime);
    void StartPTTWatchdog();
    void StopPTTWatchdog();
    void ResetPTTTurnState();
    bool SendNoContentResetInterrupt(uint64 TurnID);
    void ProcessNoContentResetBarrier();
    void LogPTTAudioSummary() const;
    void LogPTTASREventSummary() const;
    void LogASRTimeoutDiagnostics() const;
    void TraceRawServerEvent(const FDoubaoParsedFrame& Frame);
    bool IsSessionScopedEvent(int32 EventID) const;
    bool ShouldIgnoreIncomingSessionEvent(const FDoubaoParsedFrame& Frame);
    void LogIgnoredIncomingEvent(const FDoubaoParsedFrame& Frame, const TCHAR* Reason) const;
    void HandleServerCommonError(const FDoubaoParsedFrame& Frame);
    void BeginASRTimeoutRecovery();
    void RequestSessionRefresh(EDoubaoSessionRecoveryReason Reason);
    void BeginSessionRecovery();
    void BeginWebSocketRecovery(const FString& Reason);
    bool HandleRecoveryTicker(float DeltaTime);
    void StartRecoveryTicker();
    void StopRecoveryTicker();
    void FailRecovery(const FString& Reason);
    void CompleteSessionRecovery(const FString& IncomingSessionID);
    void ReportError(int32 EventID, int32 StatusCode, const FString& Message, bool bEnterErrorState = true);
    EDoubaoRealtimeState State = EDoubaoRealtimeState::Disconnected;
    FString ConnectionID;
    FString SessionID;
    FString DialogID;
    FString RuntimeBotName;
    FString RuntimeSystemRole;
    FString RuntimeSpeakingStyle;
    FString RuntimeSpeaker;
    EDoubaoInputMode RuntimeInputMode = EDoubaoInputMode::PushToTalk;
    EDoubaoLocalInputControlMode RuntimeLocalInputControlMode = EDoubaoLocalInputControlMode::PushToTalk;
    float RuntimeSpeechStartRmsThreshold = 0.008f;
    float RuntimeSpeechEndRmsThreshold = 0.004f;
    int32 RuntimeSpeechStartConfirmMs = 120;
    int32 RuntimeSpeechEndSilenceMs = 700;
    int32 RuntimePreRollMs = 300;
    int32 RuntimeMinSpeechDurationMs = 300;
    bool bRuntimeEnableVoiceBargeIn = true;
    float RuntimeBargeInStartRmsThreshold = 0.015f;
    int32 RuntimeBargeInConfirmMs = 200;
    FDoubaoTTSInfo ActiveTTSInfo;
    bool bDisconnectRequested = false;
    bool bRestoreSessionAfterReconnect = false;
    bool bIsTalking = false;
    bool bAudioTaskRequestStarted = false;
    bool bAudioSendFailureLogged = false;
    bool bCaptureRestartAttempted = false;
    bool bCaptureStallReported = false;
    bool bStaleAudioDropLogged = false;
    bool bPTTWatchdogReported = false;
    bool bVADSuppressionLogged = false;
    bool bBargeInCommittedForCurrentTurn = false;
    double BargeInCandidateStartTime = 0.0;
    int32 ReconnectAttempts = 0;
    uint64 AudioPacketsSent = 0;
    uint64 PreviousCapturedFrames = 0;
    uint64 PreviousCapturedSamples = 0;
    uint64 PreviousPcmBytesGenerated = 0;
    uint64 PreviousPacketsQueued = 0;
    uint64 PreviousPacketsDequeued = 0;
    uint64 PreviousPacketsSent = 0;
    uint64 AudioSummaryFirstTxSequence = 0;
    double LastAudioStatisticsTime = 0.0;
    double AudioCaptureStartTime = 0.0;
    double LastVADStatisticsTime = 0.0;
    FTSTicker::FDelegateHandle MicrophonePumpHandle;
    FTSTicker::FDelegateHandle ResponsePlaybackPumpHandle;
    FTSTicker::FDelegateHandle PTTWatchdogHandle;
    FTSTicker::FDelegateHandle RecoveryTickerHandle;
    FTSTicker::FDelegateHandle ReconnectHandle;

    TSharedPtr<FDoubaoWebSocketClient> WebSocketClient;
    TSharedPtr<FDoubaoMicrophoneCapture> MicrophoneCapture;
    TSharedPtr<FDoubaoAudioResampler> AudioResampler;
    TSharedPtr<FDoubaoStreamingAudioPlayer> StreamingAudioPlayer;
    TSharedPtr<FDoubaoResponsePlaybackState> ResponsePlaybackState;
    TSharedPtr<FDoubaoChatResponseAggregator> ChatResponseAggregator;
    TSharedPtr<FDoubaoASRState> ASRState;
    TSharedPtr<FDoubaoPTTTurnController> PTTTurnController;
    TSharedPtr<FDoubaoNoContentReset> NoContentReset;
    TSharedPtr<FDoubaoNoContentRecovery> NoContentRecovery;
    TSharedPtr<FDoubaoVoiceActivityDetector> VoiceActivityDetector;
    TSharedPtr<FDoubaoLocalConversationPause> LocalConversationPause;
    TSharedPtr<FDoubaoPTTAudioDiagnostics> PTTDiagnostics;
    TSharedPtr<FDoubaoOutboundSequence> OutboundSequence;
    TSharedPtr<FDoubaoInboundTransportDiagnostics> InboundTransportDiagnostics;
    TSharedPtr<FDoubaoTransportTurnDiagnostics> TransportTurnDiagnostics;
    EDoubaoSessionRecoveryState RecoveryState;
    EDoubaoSessionRecoveryReason RecoveryReason;
    FString RecoveryOldSessionID;
    FString RecoveryNewSessionID;
    FString RecoveryFailureReason;
    TSet<FString> RetiredSessionIDs;
    int32 AutomaticRecoveryAttempts = 0;
    double RecoveryStartTime = 0.0;
    double RecoveryDeadline = 0.0;
    int32 LastRawServerEvent = 0;
    double LastRawServerEventTime = 0.0;
    FString LastRawServerSessionID;
    double LastRawTTSAudioTraceTime = 0.0;
    uint64 RawTTSAudioPackets = 0;
    uint64 RawTTSAudioBytes = 0;
    bool bRawTTSAudioFirstLogged = false;
};
