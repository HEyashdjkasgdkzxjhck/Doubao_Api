#pragma once

#include "CoreMinimal.h"
#include "DoubaoRealtimeTypes.generated.h"

UENUM(BlueprintType)
enum class EDoubaoRealtimeState : uint8
{
    Disconnected,
    WebSocketConnecting,
    WebSocketConnected,
    ConnectionStarting,
    ConnectionStarted,
    SessionStarting,
    SessionActive,
    SessionFinishing,
    Error
};

UENUM(BlueprintType)
enum class EDoubaoInputMode : uint8
{
    PushToTalk,
    ServerVAD
};

UENUM(BlueprintType)
enum class EDoubaoLocalInputControlMode : uint8
{
    PushToTalk,
    VoiceActivity
};

USTRUCT(BlueprintType)
struct DOUBAOREALTIME_API FDoubaoASRResult
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    FString Text;

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    bool bIsInterim = false;

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    FString QuestionID;
};

USTRUCT(BlueprintType)
struct DOUBAOREALTIME_API FDoubaoChatResult
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    FString Content;

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    FString QuestionID;

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    FString ReplyID;
};

USTRUCT(BlueprintType)
struct DOUBAOREALTIME_API FDoubaoTTSInfo
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    FString QuestionID;

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    FString ReplyID;

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    FString Text;

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    int32 AudioBytesReceived = 0;
};

USTRUCT(BlueprintType)
struct DOUBAOREALTIME_API FDoubaoUsageInfo
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    int64 InputTokens = 0;

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    int64 OutputTokens = 0;

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    int64 TotalTokens = 0;
};

USTRUCT(BlueprintType)
struct DOUBAOREALTIME_API FDoubaoErrorInfo
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    int32 EventID = 0;

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    int32 StatusCode = 0;

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    FString Message;

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    EDoubaoRealtimeState State = EDoubaoRealtimeState::Disconnected;

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    FString SessionID;
};

USTRUCT(BlueprintType)
struct DOUBAOREALTIME_API FDoubaoSessionInfo
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    FString ConnectionID;

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    FString SessionID;

    UPROPERTY(BlueprintReadOnly, Category="Doubao Realtime")
    FString DialogID;
};
