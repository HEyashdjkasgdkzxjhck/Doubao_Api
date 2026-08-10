#pragma once

#include "CoreMinimal.h"

class IWebSocket;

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
    using FBinaryMessageCallback = TFunction<void(TArray<uint8>&&)>;

    FDoubaoWebSocketClient() = default;
    ~FDoubaoWebSocketClient();

    void SetCallbacks(
        FConnectedCallback InConnected,
        FErrorCallback InError,
        FClosedCallback InClosed,
        FBinaryMessageCallback InBinaryMessage);

    bool Connect(const FDoubaoWebSocketConfig& Config, FString& OutError);
    void Disconnect(int32 Code = 1000, const FString& Reason = TEXT("Client disconnect"));
    void Shutdown();
    bool SendBinary(TConstArrayView<uint8> Data, FString& OutError);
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
    TArray<uint8> FragmentBuffer;
    bool bShuttingDown = false;

    FDelegateHandle ConnectedHandle;
    FDelegateHandle ConnectionErrorHandle;
    FDelegateHandle ClosedHandle;
    FDelegateHandle MessageHandle;
    FDelegateHandle BinaryMessageHandle;

    FConnectedCallback ConnectedCallback;
    FErrorCallback ErrorCallback;
    FClosedCallback ClosedCallback;
    FBinaryMessageCallback BinaryMessageCallback;
};
