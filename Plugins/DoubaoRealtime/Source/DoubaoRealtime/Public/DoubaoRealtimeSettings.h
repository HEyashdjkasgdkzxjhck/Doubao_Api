#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DoubaoRealtimeTypes.h"
#include "DoubaoRealtimeSettings.generated.h"

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Doubao Realtime"))
class DOUBAOREALTIME_API UDoubaoRealtimeSettings : public UDeveloperSettings
{
    GENERATED_BODY()

public:
    UDoubaoRealtimeSettings();

    virtual FName GetCategoryName() const override;
#if WITH_EDITOR
    virtual FText GetSectionText() const override;
#endif

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Connection")
    FString Endpoint;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Authentication", meta=(DisplayName="App ID"))
    FString AppID;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Authentication", meta=(PasswordField=true))
    FString AccessKey;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Authentication", meta=(DisplayName="Resource ID"))
    FString ResourceID;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Authentication")
    FString AppKey;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Dialogue")
    FString Model;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Dialogue")
    FString Speaker;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Dialogue")
    EDoubaoInputMode InputMode = EDoubaoInputMode::PushToTalk;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Voice Activity")
    EDoubaoLocalInputControlMode LocalInputControlMode = EDoubaoLocalInputControlMode::PushToTalk;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Voice Activity", meta=(ClampMin="0.001", ClampMax="0.1"))
    float SpeechStartRmsThreshold = 0.008f;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Voice Activity", meta=(ClampMin="0.0005", ClampMax="0.1"))
    float SpeechEndRmsThreshold = 0.004f;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Voice Activity", meta=(ClampMin="60", ClampMax="500"))
    int32 SpeechStartConfirmMs = 120;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Voice Activity", meta=(ClampMin="300", ClampMax="2000"))
    int32 SpeechEndSilenceMs = 700;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Voice Activity", meta=(ClampMin="0", ClampMax="1000"))
    int32 PreRollMs = 300;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Voice Activity", meta=(ClampMin="100", ClampMax="1000"))
    int32 MinSpeechDurationMs = 300;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Voice Activity|Barge In")
    bool bEnableVoiceBargeIn = true;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Voice Activity|Barge In",
        meta=(ClampMin="0.005", ClampMax="0.1"))
    float BargeInStartRmsThreshold = 0.015f;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Voice Activity|Barge In",
        meta=(ClampMin="100", ClampMax="600"))
    int32 BargeInConfirmMs = 200;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Dialogue")
    FString BotName;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Dialogue", meta=(MultiLine=true))
    FString SystemRole;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Dialogue", meta=(MultiLine=true))
    FString SpeakingStyle;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Audio", meta=(ClampMin="8000", ClampMax="48000"))
    int32 OutputSampleRate = 24000;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Audio", meta=(ClampMin="-50", ClampMax="100"))
    int32 SpeechRate = 0;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Audio", meta=(ClampMin="-50", ClampMax="100"))
    int32 LoudnessRate = 0;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Features")
    bool bEnableLoudnessNormalization = true;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Features")
    bool bEnableConversationTruncate = true;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Features")
    bool bEnableWebSearch = false;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Recovery", meta=(ClampMin="0", ClampMax="10"))
    int32 MaxReconnectAttempts = 3;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Recovery", meta=(ClampMin="0.1", ClampMax="60.0"))
    float ReconnectDelay = 2.0f;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Recovery", meta=(ClampMin="1.0", ClampMax="3.0"))
    float MinPushToTalkDurationSeconds = 1.0f;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Recovery", meta=(ClampMin="1.0", ClampMax="60.0"))
    float ASRCompletionWatchdogSeconds = 8.0f;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Recovery", meta=(ClampMin="0.5", ClampMax="5.0"))
    float SessionRecoveryGraceTimeoutSeconds = 1.5f;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Recovery", meta=(ClampMin="3.0", ClampMax="30.0"))
    float SessionRecoveryTimeoutSeconds = 4.0f;

    UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Recovery", meta=(ClampMin="1", ClampMax="2"))
    int32 MaxAutomaticRecoveryAttempts = 2;
};
