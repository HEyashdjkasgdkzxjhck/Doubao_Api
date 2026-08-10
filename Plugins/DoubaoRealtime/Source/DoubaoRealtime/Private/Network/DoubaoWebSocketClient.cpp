#include "Network/DoubaoWebSocketClient.h"

#include "DoubaoRealtimeLog.h"
#include "IWebSocket.h"
#include "Modules/ModuleManager.h"
#include "WebSocketsModule.h"

namespace
{
    constexpr int32 MaxAssembledMessageBytes = 32 * 1024 * 1024;
}

FDoubaoWebSocketClient::~FDoubaoWebSocketClient()
{
    Shutdown();
}

void FDoubaoWebSocketClient::SetCallbacks(
    FConnectedCallback InConnected,
    FErrorCallback InError,
    FClosedCallback InClosed,
    FBinaryMessageCallback InBinaryMessage)
{
    ConnectedCallback = MoveTemp(InConnected);
    ErrorCallback = MoveTemp(InError);
    ClosedCallback = MoveTemp(InClosed);
    BinaryMessageCallback = MoveTemp(InBinaryMessage);
}

bool FDoubaoWebSocketClient::Connect(const FDoubaoWebSocketConfig& Config, FString& OutError)
{
    if (Socket.IsValid())
    {
        OutError = TEXT("A WebSocket instance already exists");
        return false;
    }

    if (Config.Endpoint.IsEmpty() || Config.AppID.IsEmpty() || Config.AccessKey.IsEmpty() ||
        Config.ResourceID.IsEmpty() || Config.AppKey.IsEmpty() || Config.ConnectionID.IsEmpty())
    {
        OutError = TEXT("Endpoint, App ID, Access Key, Resource ID, App Key, and Connection ID are required");
        return false;
    }

    FWebSocketsModule& WebSocketsModule = FModuleManager::LoadModuleChecked<FWebSocketsModule>(TEXT("WebSockets"));

    TMap<FString, FString> Headers;
    Headers.Add(TEXT("X-Api-App-ID"), Config.AppID);
    Headers.Add(TEXT("X-Api-Access-Key"), Config.AccessKey);
    Headers.Add(TEXT("X-Api-Resource-Id"), Config.ResourceID);
    Headers.Add(TEXT("X-Api-App-Key"), Config.AppKey);
    Headers.Add(TEXT("X-Api-Connect-Id"), Config.ConnectionID);

    bShuttingDown = false;
    ResetFragmentBuffer();
    Socket = WebSocketsModule.CreateWebSocket(Config.Endpoint, FString(), Headers);
    BindDelegates();

    UE_LOG(LogDoubaoRealtime, Log, TEXT("WebSocket Connecting Endpoint=%s ConnectionID=%s"), *Config.Endpoint, *Config.ConnectionID);
    Socket->Connect();
    return true;
}

void FDoubaoWebSocketClient::Disconnect(int32 Code, const FString& Reason)
{
    if (!Socket.IsValid())
    {
        return;
    }

    if (Socket->IsConnected())
    {
        Socket->Close(Code, Reason);
    }
    else
    {
        UnbindDelegates();
        Socket.Reset();
        ResetFragmentBuffer();
    }
}

void FDoubaoWebSocketClient::Shutdown()
{
    bShuttingDown = true;
    if (Socket.IsValid())
    {
        UnbindDelegates();
        if (Socket->IsConnected())
        {
            Socket->Close(1000, TEXT("Subsystem shutdown"));
        }
        Socket.Reset();
    }
    ResetFragmentBuffer();
}

bool FDoubaoWebSocketClient::SendBinary(TConstArrayView<uint8> Data, FString& OutError)
{
    if (!Socket.IsValid() || !Socket->IsConnected())
    {
        OutError = TEXT("WebSocket is not connected");
        return false;
    }

    if (Data.IsEmpty())
    {
        OutError = TEXT("Cannot send an empty binary frame");
        return false;
    }

    Socket->Send(Data.GetData(), static_cast<SIZE_T>(Data.Num()), true);
    return true;
}

bool FDoubaoWebSocketClient::IsConnected() const
{
    return Socket.IsValid() && Socket->IsConnected();
}

void FDoubaoWebSocketClient::BindDelegates()
{
    check(Socket.IsValid());
    ConnectedHandle = Socket->OnConnected().AddRaw(this, &FDoubaoWebSocketClient::HandleConnected);
    ConnectionErrorHandle = Socket->OnConnectionError().AddRaw(this, &FDoubaoWebSocketClient::HandleConnectionError);
    ClosedHandle = Socket->OnClosed().AddRaw(this, &FDoubaoWebSocketClient::HandleClosed);
    MessageHandle = Socket->OnMessage().AddRaw(this, &FDoubaoWebSocketClient::HandleTextMessage);
    BinaryMessageHandle = Socket->OnBinaryMessage().AddRaw(this, &FDoubaoWebSocketClient::HandleBinaryMessage);
}

void FDoubaoWebSocketClient::UnbindDelegates()
{
    if (!Socket.IsValid())
    {
        return;
    }

    Socket->OnConnected().Remove(ConnectedHandle);
    Socket->OnConnectionError().Remove(ConnectionErrorHandle);
    Socket->OnClosed().Remove(ClosedHandle);
    Socket->OnMessage().Remove(MessageHandle);
    Socket->OnBinaryMessage().Remove(BinaryMessageHandle);
    ConnectedHandle.Reset();
    ConnectionErrorHandle.Reset();
    ClosedHandle.Reset();
    MessageHandle.Reset();
    BinaryMessageHandle.Reset();
}

void FDoubaoWebSocketClient::HandleConnected()
{
    UE_LOG(LogDoubaoRealtime, Log, TEXT("WebSocket Connected"));
    if (!bShuttingDown && ConnectedCallback)
    {
        ConnectedCallback();
    }
}

void FDoubaoWebSocketClient::HandleConnectionError(const FString& Error)
{
    UE_LOG(LogDoubaoRealtime, Error, TEXT("WebSocket connection error: %s"), *Error);
    if (!bShuttingDown && ErrorCallback)
    {
        ErrorCallback(Error);
    }
}

void FDoubaoWebSocketClient::HandleClosed(int32 StatusCode, const FString& Reason, bool bWasClean)
{
    UE_LOG(LogDoubaoRealtime, Log, TEXT("WebSocket closed Code=%d Clean=%s Reason=%s"), StatusCode, bWasClean ? TEXT("true") : TEXT("false"), *Reason);
    if (!bShuttingDown && ClosedCallback)
    {
        ClosedCallback(StatusCode, Reason, bWasClean);
    }

    UnbindDelegates();
    Socket.Reset();
    ResetFragmentBuffer();
}

void FDoubaoWebSocketClient::HandleTextMessage(const FString& Message)
{
    UE_LOG(LogDoubaoRealtime, Warning, TEXT("Ignoring unexpected text WebSocket message (%d characters); Doubao protocol requires binary frames"), Message.Len());
}

void FDoubaoWebSocketClient::HandleBinaryMessage(const void* Data, SIZE_T Size, bool bIsLastFragment)
{
    if (bShuttingDown || !Data || Size == 0)
    {
        return;
    }

    TArray<uint8> CompletedMessage;
    FString AssemblyError;
    {
        FScopeLock Lock(&FragmentMutex);
        if (Size > static_cast<SIZE_T>(MAX_int32) || FragmentBuffer.Num() > MaxAssembledMessageBytes - static_cast<int32>(Size))
        {
            FragmentBuffer.Reset();
            AssemblyError = TEXT("Incoming binary WebSocket message exceeded the 32 MiB safety limit");
        }
        else
        {
            FragmentBuffer.Append(static_cast<const uint8*>(Data), static_cast<int32>(Size));
            if (bIsLastFragment)
            {
                CompletedMessage = MoveTemp(FragmentBuffer);
                FragmentBuffer.Reset();
                FragmentBuffer.Reserve(64 * 1024);
            }
        }
    }

    if (!AssemblyError.IsEmpty())
    {
        if (ErrorCallback)
        {
            ErrorCallback(AssemblyError);
        }
        return;
    }

    if (!CompletedMessage.IsEmpty() && BinaryMessageCallback)
    {
        BinaryMessageCallback(MoveTemp(CompletedMessage));
    }
}

void FDoubaoWebSocketClient::ResetFragmentBuffer()
{
    FScopeLock Lock(&FragmentMutex);
    FragmentBuffer.Reset();
    FragmentBuffer.Reserve(64 * 1024);
}
