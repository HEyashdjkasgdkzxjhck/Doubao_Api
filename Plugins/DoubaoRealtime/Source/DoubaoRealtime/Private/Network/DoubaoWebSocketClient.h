#pragma once

#include "CoreMinimal.h"
#include "Diagnostics/DoubaoWebSocketFragmentAssembler.h"

class IWebSocket;

struct FDoubaoWebSocketLevelZeroFrame
{
    uint64 FrameSequence = 0;
    uint64 AssemblyID = 0;
    int32 FragmentIndex = 0;
    int32 FragmentBytes = 0;
    int32 AccumulatedBytes = 0;
    bool bIsFinalFragment = false;
    double Timestamp = 0.0;
    uint32 ThreadID = 0;
    bool bGameThread = false;
    FString FirstHeaderBytes;
};

struct FDoubaoCompletedWebSocketMessage
{
    TArray<uint8> Bytes;
    uint64 LastFrameSequence = 0;
    uint64 AssemblyID = 0;
    int32 FragmentCount = 0;
    double CompletionTimestamp = 0.0;
};

struct FDoubaoWebSocketConfig
{
    FString Endpoint;
    FString AppID;
    FString AccessKey;
    FString ResourceID;
    FString AppKey;
    FString ConnectionID;
};

class FDoubaoWebSocketClient final
{
public:
    using FConnectedCallback = TFunction<void()>;
    using FErrorCallback = TFunction<void(const FString&)>;
    using FClosedCallback = TFunction<void(int32, const FString&, bool)>;
    using FLevelZeroFrameCallback = TFunction<void(const FDoubaoWebSocketLevelZeroFrame&)>;
    using FBinaryMessageCallback = TFunction<void(FDoubaoCompletedWebSocketMessage&&)>;

    FDoubaoWebSocketClient() = default;
    ~FDoubaoWebSocketClient();

    void SetCallbacks(
        FConnectedCallback InConnected,
        FErrorCallback InError,
        FClosedCallback InClosed,
        FLevelZeroFrameCallback InLevelZeroFrame,
        FBinaryMessageCallback InBinaryMessage);

    bool Connect(const FDoubaoWebSocketConfig& Config, FString& OutError);
    void Disconnect(int32 Code = 1000, const FString& Reason = TEXT("Client disconnect"));
    void Shutdown();
    bool SendBinary(
        TConstArrayView<uint8> Data,
        FString& OutError,
        int32 EventID = 0,
        uint64 OutboundSequence = 0,
        int32 PayloadBytes = 0);
    bool IsConnected() const;

private:
    void BindDelegates();
    void UnbindDelegates();
    void HandleConnected();
    void HandleConnectionError(const FString& Error);
    void HandleClosed(int32 StatusCode, const FString& Reason, bool bWasClean);
    void HandleTextMessage(const FString& Message);
    void HandleBinaryMessage(const void* Data, SIZE_T Size, bool bIsLastFragment);
    void ResetFragmentBuffer();

    TSharedPtr<IWebSocket> Socket;
    mutable FCriticalSection FragmentMutex;
    FDoubaoWebSocketFragmentAssembler FragmentAssembler;
    uint64 InboundWebSocketFrameSequence = 0;
    uint64 LastOutboundSequence = 0;
    bool bShuttingDown = false;

    FDelegateHandle ConnectedHandle;
    FDelegateHandle ConnectionErrorHandle;
    FDelegateHandle ClosedHandle;
    FDelegateHandle MessageHandle;
    FDelegateHandle BinaryMessageHandle;

    FConnectedCallback ConnectedCallback;
    FErrorCallback ErrorCallback;
    FClosedCallback ClosedCallback;
    FLevelZeroFrameCallback LevelZeroFrameCallback;
    FBinaryMessageCallback BinaryMessageCallback;
};
