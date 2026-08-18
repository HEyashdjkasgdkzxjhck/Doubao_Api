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
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDoubaoChatEvent, const FDoubaoChatResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDoubaoChatCompletedEvent, const FDoubaoChatResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDoubaoTTSEvent, const FDoubaoTTSInfo&, Info);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDoubaoUsageEvent, const FDoubaoUsageInfo&, Usage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDoubaoStateChangedEvent, EDoubaoRealtimeState, PreviousState, EDoubaoRealtimeState, NewState);

class FDoubaoWebSocketClient;
class FDoubaoMicrophoneCapture;
class FDoubaoAudioResampler;
class FDoubaoStreamingAudioPlayer;
struct FDoubaoResponsePlaybackState;
class FDoubaoChatResponseAggregator;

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

private:
    void SetState(EDoubaoRealtimeState NewState);
    void ConnectInternal();
    void ScheduleReconnect();
    void CancelReconnect();
    bool HandleReconnect(float DeltaTime);
    void HandleWebSocketConnected();
    void HandleWebSocketError(const FString& Message);
    void HandleWebSocketClosed(int32 StatusCode, const FString& Reason, bool bWasClean);
    void HandleBinaryMessage(TArray<uint8>&& Message);
    bool SendJsonEvent(int32 EventID, const FString& JsonPayload, const FString& EventSessionID = FString());
    bool SendAudioEvent(TConstArrayView<uint8> PcmBytes);
    bool PumpMicrophonePackets(float DeltaTime);
    bool PumpResponsePlayback(float DeltaTime);
    int32 DrainMicrophonePackets(int32 MaxPackets);
    void LogAudioStatistics(bool bForce);
    void StopAudioInput(bool bSendEndASR);
    void ShutdownSessionAudio();
    bool ShouldInterruptCurrentResponse() const;
    void InterruptCurrentResponseInternal(bool bSendClientInterrupt);
    void RefreshResponsePlaybackState();
    void AppendChatFragment(const FDoubaoChatResult& Fragment);
    void CompleteChatResponse(const FString& QuestionID, const FString& ReplyID);
    void ClearPendingChatResponses();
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
    FDoubaoTTSInfo ActiveTTSInfo;
    bool bDisconnectRequested = false;
    bool bIsTalking = false;
    bool bAudioTaskRequestStarted = false;
    bool bAudioSendFailureLogged = false;
    bool bCaptureRestartAttempted = false;
    bool bCaptureStallReported = false;
    bool bStaleAudioDropLogged = false;
    int32 ReconnectAttempts = 0;
    uint64 AudioPacketsSent = 0;
    uint64 PreviousCapturedFrames = 0;
    uint64 PreviousCapturedSamples = 0;
    uint64 PreviousPcmBytesGenerated = 0;
    uint64 PreviousPacketsQueued = 0;
    uint64 PreviousPacketsDequeued = 0;
    uint64 PreviousPacketsSent = 0;
    double LastAudioStatisticsTime = 0.0;
    double AudioCaptureStartTime = 0.0;
    FTSTicker::FDelegateHandle MicrophonePumpHandle;
    FTSTicker::FDelegateHandle ResponsePlaybackPumpHandle;
    FTSTicker::FDelegateHandle ReconnectHandle;

    TSharedPtr<FDoubaoWebSocketClient> WebSocketClient;
    TSharedPtr<FDoubaoMicrophoneCapture> MicrophoneCapture;
    TSharedPtr<FDoubaoAudioResampler> AudioResampler;
    TSharedPtr<FDoubaoStreamingAudioPlayer> StreamingAudioPlayer;
    TSharedPtr<FDoubaoResponsePlaybackState> ResponsePlaybackState;
    TSharedPtr<FDoubaoChatResponseAggregator> ChatResponseAggregator;
};
